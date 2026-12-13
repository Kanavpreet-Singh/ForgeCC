#include "forge/semantic/analyzer.hpp"

#include <limits>
#include <optional>
#include <string>
#include <unordered_map>

#include "forge/support/suggest.hpp"

namespace forge {
namespace {

using namespace ast;

constexpr const char* kBuiltinPrint = "print";
/// Upper bound on array storage per function, so frames fit on the stack.
constexpr std::int64_t kMaxArraySlotsPerFunction = 1 << 19;

bool failed_or_never(Type t) { return t.kind == TypeKind::Error || t.kind == TypeKind::Never; }

class Analyzer {
public:
    Analyzer(Program& program, DiagnosticEngine& diagnostics) : program_(program), diagnostics_(diagnostics) {}

    bool run() {
        const std::size_t errors_before = diagnostics_.error_count();
        collect_signatures();
        for (auto& fn : program_.functions) function(*fn);
        check_main();
        return diagnostics_.error_count() == errors_before;
    }

private:
    // ---- declarations ----------------------------------------------------

    void collect_signatures() {
        for (const auto& fn : program_.functions) {
            if (fn->name == kBuiltinPrint) {
                diagnostics_.error("E0201", fn->name_span, "`print` is built in and cannot be redefined");
            } else if (!functions_.emplace(fn->name, fn.get()).second) {
                diagnostics_.error("E0201", fn->name_span, "function `" + fn->name + "` is defined more than once");
            }
            if (fn->return_type.is_array()) {
                diagnostics_.error("E0209", fn->return_span, "functions cannot return arrays")
                    .with_help("pass a `mut` array parameter and write the result into it");
            }
        }
    }

    void check_main() {
        const auto found = functions_.find("main");
        if (found == functions_.end()) {
            diagnostics_.error("E0210", {0, 0}, "the program has no `main` function")
                .with_help("add `fn main() -> i64 { 0 }`");
            return;
        }
        const FunctionDecl& main = *found->second;
        if (!main.params.empty() || main.return_type != Type::i64()) {
            diagnostics_.error("E0210", main.name_span, "`main` must be declared as `fn main() -> i64`");
        }
    }

    void function(FunctionDecl& fn) {
        current_ = &fn;
        array_slots_ = 0;
        scopes_.clear();
        loops_.clear();
        push_scope();
        for (const Param& param : fn.params) {
            if (scopes_.back().count(param.name) != 0) {
                diagnostics_.error("E0202", param.span, "parameter `" + param.name + "` is declared twice");
            }
            declare(param.name, param.type, param.is_mutable, true);
        }

        const Type body = block(*fn.body);
        if (!failed_or_never(body) && !fn.return_type.is_array() && body != fn.return_type) {
            if (!fn.body->tail || body == Type::unit()) {
                diagnostics_.error("E0208", fn.name_span,
                                   "function `" + fn.name + "` does not return a value on every path")
                    .with_label("expected `" + fn.return_type.str() + "`");
            } else {
                mismatch(fn.body->tail->span, fn.return_type, body);
            }
        }
        pop_scope();
    }

    // ---- scopes ----------------------------------------------------------

    void push_scope() { scopes_.emplace_back(); }
    void pop_scope() { scopes_.pop_back(); }

    LocalId declare(const std::string& name, Type type, bool is_mutable, bool is_param = false) {
        const auto id = static_cast<LocalId>(current_->locals.size());
        current_->locals.push_back({name, type, is_mutable, is_param});
        scopes_.back()[name] = id;
        return id;
    }

    [[nodiscard]] LocalId lookup(const std::string& name) const {
        for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
            if (const auto found = scope->find(name); found != scope->end()) return found->second;
        }
        return kNoLocal;
    }

    [[nodiscard]] const Local& local(LocalId id) const { return current_->locals[static_cast<std::size_t>(id)]; }

    // ---- errors ----------------------------------------------------------

    void mismatch(SourceSpan span, Type expected, Type actual) {
        diagnostics_.error("E0203", span, "mismatched types")
            .with_label("expected `" + expected.str() + "`, found `" + actual.str() + "`");
    }

    /// Reports a mismatch unless `e` already failed or never returns.
    bool expect(const Expr& e, Type expected) {
        if (failed_or_never(e.type) || e.type == expected) return true;
        mismatch(e.span, expected, e.type);
        return false;
    }

    void undefined_variable(const NameExpr& name) {
        auto& d = diagnostics_.error("E0021", name.span, "undefined variable `" + name.name + "`")
                      .with_label("not found in this scope");
        std::vector<std::string> visible;
        for (const auto& scope : scopes_) {
            for (const auto& entry : scope) visible.push_back(entry.first);
        }
        if (const std::string close = closest_match(name.name, visible); !close.empty()) {
            d.with_help("did you mean `" + close + "`?");
        }
    }

    // ---- statements ------------------------------------------------------

    Type block(BlockExpr& b) {
        push_scope();
        bool diverges = false;
        bool warned = false;
        for (auto& s : b.statements) {
            if (diverges && !warned) {
                diagnostics_.warning("W0001", s->span, "unreachable statement");
                warned = true;
            }
            if (statement(*s)) diverges = true;
        }
        Type result = Type::unit();
        if (b.tail) result = value(*b.tail);
        pop_scope();
        if (diverges) result = Type::never();
        b.type = result;
        return result;
    }

    /// Returns true when control cannot continue past the statement.
    bool statement(Stmt& s) {
        switch (s.kind) {
            case StmtKind::Let: return let(static_cast<LetStmt&>(s));
            case StmtKind::Assign: return assign(static_cast<AssignStmt&>(s));
            case StmtKind::Expr: return value(*static_cast<ExprStmt&>(s).expr).kind == TypeKind::Never;
            case StmtKind::Return: {
                auto& ret = static_cast<ReturnStmt&>(s);
                if (ret.value) {
                    value(*ret.value);
                    if (!current_->return_type.is_array()) expect(*ret.value, current_->return_type);
                } else if (current_->return_type != Type::unit()) {
                    mismatch(ret.span, current_->return_type, Type::unit());
                }
                return true;
            }
            case StmtKind::While: return while_loop(static_cast<WhileStmt&>(s));
            case StmtKind::For: return for_loop(static_cast<ForStmt&>(s));
            case StmtKind::Break:
            case StmtKind::Continue:
                if (loops_.empty()) {
                    diagnostics_.error("E0217", s.span,
                                       std::string(s.kind == StmtKind::Break ? "`break`" : "`continue`") +
                                           " outside of a loop");
                } else if (s.kind == StmtKind::Break) {
                    loops_.back() = true;
                }
                return true;
        }
        return false;
    }

    bool let(LetStmt& s) {
        const bool builds_array = s.value->kind == ExprKind::ArrayLit || s.value->kind == ExprKind::ArrayRepeat;
        Type type = builds_array ? raw(*s.value) : value(*s.value);
        const bool diverges = type.kind == TypeKind::Never;

        if (s.declared_type) {
            expect(*s.value, *s.declared_type);
            type = *s.declared_type;
            if (type.is_array() && !builds_array) {
                diagnostics_.error("E0209", s.value->span, "arrays cannot be copied")
                    .with_help("initialise the array with `[value; length]` or a list");
            }
        } else if (type.kind == TypeKind::Unit) {
            diagnostics_.error("E0206", s.value->span, "cannot bind a value of type `()`");
            type = Type::error();
        } else if (diverges) {
            type = Type::error();
        }

        if (type.is_array()) {
            array_slots_ += type.length;
            if (array_slots_ > kMaxArraySlotsPerFunction) {
                diagnostics_.error("E0105", s.span, "arrays in this function are too large for the stack");
            }
        }
        if (scopes_.back().count(s.name) != 0) {
            diagnostics_.error("E0202", s.name_span, "`" + s.name + "` is already declared in this block");
        }
        s.local = declare(s.name, type, s.is_mutable);
        return diverges;
    }

    bool assign(AssignStmt& s) {
        Type target = Type::error();
        LocalId root = kNoLocal;
        if (s.place->kind == ExprKind::Name) {
            target = raw(*s.place);
            root = static_cast<NameExpr&>(*s.place).local;
            if (target.is_array()) {
                diagnostics_.error("E0209", s.place->span, "arrays cannot be assigned as a whole");
                target = Type::error();
            }
        } else {
            target = value(*s.place);
            const auto& index = static_cast<IndexExpr&>(*s.place);
            if (index.base->kind == ExprKind::Name) root = static_cast<NameExpr&>(*index.base).local;
        }
        if (root != kNoLocal && !local(root).is_mutable) {
            diagnostics_.error("E0216", s.place->span, "cannot assign to immutable variable `" + local(root).name + "`")
                .with_help("declare it with `mut`");
        }

        const Type source = value(*s.value);
        if (s.op && !failed_or_never(target) && !failed_or_never(source)) {
            binary_result(*s.op, target, source, s.span);
        } else if (!s.op && target.kind != TypeKind::Error) {
            expect(*s.value, target);
        }
        return source.kind == TypeKind::Never;
    }

    bool while_loop(WhileStmt& s) {
        value(*s.condition);
        expect(*s.condition, Type::boolean());
        loops_.push_back(false);
        block(*s.body);
        const bool broke = loops_.back();
        loops_.pop_back();
        // `while true` without `break` never finishes.
        const bool forever =
            s.condition->kind == ExprKind::BoolLit && static_cast<BoolLitExpr&>(*s.condition).value && !broke;
        return forever || s.condition->type.kind == TypeKind::Never;
    }

    bool for_loop(ForStmt& s) {
        value(*s.begin);
        expect(*s.begin, Type::i64());
        value(*s.end);
        expect(*s.end, Type::i64());
        push_scope();
        s.local = declare(s.name, Type::i64(), false);
        loops_.push_back(false);
        block(*s.body);
        loops_.pop_back();
        pop_scope();
        return false;
    }

    // ---- expressions -----------------------------------------------------

    /// Checks an expression used as a value, where arrays are not allowed.
    Type value(Expr& e) {
        const Type type = raw(e);
        if (!type.is_array()) return type;
        diagnostics_.error("E0209", e.span, "arrays cannot be used as values")
            .with_help("index an element, or pass the array variable to a function");
        e.type = Type::error();
        return e.type;
    }

    /// Checks an expression without restricting its type.
    Type raw(Expr& e) {
        e.type = infer(e);
        return e.type;
    }

    Type infer(Expr& e) {
        switch (e.kind) {
            case ExprKind::IntLit:
                if (static_cast<IntLitExpr&>(e).value >
                    static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                    diagnostics_.error("E0204", e.span, "integer literal does not fit in `i64`");
                }
                return Type::i64();
            case ExprKind::FloatLit: return Type::f64();
            case ExprKind::BoolLit: return Type::boolean();
            case ExprKind::Name: {
                auto& name = static_cast<NameExpr&>(e);
                name.local = lookup(name.name);
                if (name.local == kNoLocal) {
                    undefined_variable(name);
                    return Type::error();
                }
                return local(name.local).type;
            }
            case ExprKind::Unary: return unary(static_cast<UnaryExpr&>(e));
            case ExprKind::Binary: {
                auto& binary = static_cast<BinaryExpr&>(e);
                const Type lhs = value(*binary.lhs);
                const Type rhs = value(*binary.rhs);
                if (lhs.kind == TypeKind::Never || rhs.kind == TypeKind::Never) return Type::never();
                if (lhs.kind == TypeKind::Error || rhs.kind == TypeKind::Error) return Type::error();
                return binary_result(binary.op, lhs, rhs, binary.span);
            }
            case ExprKind::Cast: return cast(static_cast<CastExpr&>(e));
            case ExprKind::Call: return call(static_cast<CallExpr&>(e));
            case ExprKind::Index: return index(static_cast<IndexExpr&>(e));
            case ExprKind::ArrayLit: return array_literal(static_cast<ArrayLitExpr&>(e));
            case ExprKind::ArrayRepeat: {
                auto& repeat = static_cast<ArrayRepeatExpr&>(e);
                const Type element = value(*repeat.value);
                if (failed_or_never(element)) return Type::error();
                if (!element.is_scalar()) return bad_element(repeat.value->span);
                return Type::array(element.kind, static_cast<std::int64_t>(repeat.count));
            }
            case ExprKind::If: return if_expr(static_cast<IfExpr&>(e));
            case ExprKind::Block: return block(static_cast<BlockExpr&>(e));
        }
        return Type::error();
    }

    Type unary(UnaryExpr& e) {
        // `-9223372036854775808` is valid although the literal alone is not.
        if (e.op == UnaryOp::Neg && e.operand->kind == ExprKind::IntLit &&
            static_cast<IntLitExpr&>(*e.operand).value == (std::uint64_t{1} << 63)) {
            e.operand->type = Type::i64();
            return Type::i64();
        }
        const Type operand = value(*e.operand);
        if (failed_or_never(operand)) return operand;
        const bool ok = e.op == UnaryOp::Neg ? operand.is_numeric() : operand.kind == TypeKind::Bool;
        if (ok) return operand;
        diagnostics_.error("E0203", e.span,
                           std::string(e.op == UnaryOp::Neg ? "cannot negate" : "cannot apply `!` to") + " `" +
                               operand.str() + "`");
        return Type::error();
    }

    Type binary_result(BinaryOp op, Type lhs, Type rhs, SourceSpan span) {
        const auto reject = [&](const std::string& needs) {
            diagnostics_.error("E0203", span, "mismatched types")
                .with_label("operator needs " + needs + ", found `" + lhs.str() + "` and `" + rhs.str() + "`");
            return Type::error();
        };
        const bool same = lhs == rhs;
        switch (op) {
            case BinaryOp::Add:
            case BinaryOp::Sub:
            case BinaryOp::Mul:
            case BinaryOp::Div:
                return same && lhs.is_numeric() ? lhs : reject("two `i64` or two `f64`");
            case BinaryOp::Rem:
            case BinaryOp::BitAnd:
            case BinaryOp::BitOr:
            case BinaryOp::BitXor:
            case BinaryOp::Shl:
            case BinaryOp::Shr:
                return same && lhs == Type::i64() ? lhs : reject("two `i64`");
            case BinaryOp::Eq:
            case BinaryOp::Ne:
                return same && lhs.is_scalar() ? Type::boolean() : reject("two values of one scalar type");
            case BinaryOp::Lt:
            case BinaryOp::Le:
            case BinaryOp::Gt:
            case BinaryOp::Ge:
                return same && lhs.is_numeric() ? Type::boolean() : reject("two `i64` or two `f64`");
            case BinaryOp::And:
            case BinaryOp::Or:
                return same && lhs == Type::boolean() ? lhs : reject("two `bool`");
        }
        return Type::error();
    }

    Type cast(CastExpr& e) {
        const Type from = value(*e.operand);
        if (failed_or_never(from)) return from;
        const bool ok = from == e.target ? from.is_scalar()
                                         : (from.is_numeric() && e.target.is_numeric()) ||
                                               (from == Type::boolean() && e.target == Type::i64());
        if (ok) return e.target;
        diagnostics_.error("E0205", e.span, "cannot cast `" + from.str() + "` to `" + e.target.str() + "`");
        return Type::error();
    }

    Type call(CallExpr& e) {
        if (e.callee == kBuiltinPrint) {
            for (auto& arg : e.args) value(*arg);
            if (e.args.size() != 1) {
                arity(e, 1);
            } else if (e.args[0]->type.kind == TypeKind::Unit) {
                diagnostics_.error("E0203", e.args[0]->span, "`print` needs an `i64`, `f64` or `bool`");
            }
            return Type::unit();
        }

        const auto found = functions_.find(e.callee);
        if (found == functions_.end()) {
            auto& d = diagnostics_.error("E0211", e.callee_span, "undefined function `" + e.callee + "`");
            std::vector<std::string> names{kBuiltinPrint};
            for (const auto& entry : functions_) names.push_back(entry.first);
            if (const std::string close = closest_match(e.callee, names); !close.empty()) {
                d.with_help("did you mean `" + close + "`?");
            }
            for (auto& arg : e.args) raw(*arg);
            return Type::error();
        }

        const FunctionDecl& fn = *found->second;
        if (e.args.size() != fn.params.size()) arity(e, fn.params.size());
        for (std::size_t i = 0; i < e.args.size(); ++i) {
            if (i < fn.params.size() && fn.params[i].type.is_array()) {
                array_argument(*e.args[i], fn.params[i]);
            } else {
                value(*e.args[i]);
                if (i < fn.params.size()) expect(*e.args[i], fn.params[i].type);
            }
        }
        return fn.return_type.is_array() ? Type::error() : fn.return_type;
    }

    void array_argument(Expr& arg, const Param& param) {
        const Type type = raw(arg);
        if (!expect(arg, param.type) || type.kind == TypeKind::Error) return;
        if (arg.kind != ExprKind::Name) {
            diagnostics_.error("E0209", arg.span, "an array argument must be a variable");
            return;
        }
        const LocalId id = static_cast<NameExpr&>(arg).local;
        if (param.is_mutable && id != kNoLocal && !local(id).is_mutable) {
            diagnostics_.error("E0213", arg.span, "`" + local(id).name + "` must be mutable to be passed here")
                .with_help("declare it with `let mut`");
        }
    }

    void arity(const CallExpr& e, std::size_t expected) {
        diagnostics_.error("E0212", e.span,
                           "function `" + e.callee + "` takes " + std::to_string(expected) + " argument(s) but " +
                               std::to_string(e.args.size()) + " were given");
    }

    Type index(IndexExpr& e) {
        const Type base = raw(*e.base);
        value(*e.index);
        expect(*e.index, Type::i64());
        if (base.kind == TypeKind::Error) return Type::error();
        if (!base.is_array() || e.base->kind != ExprKind::Name) {
            diagnostics_.error("E0214", e.base->span, "only array variables can be indexed")
                .with_label("this has type `" + base.str() + "`");
            return Type::error();
        }
        if (const auto constant = constant_index(*e.index);
            constant && (*constant < 0 || *constant >= base.length)) {
            diagnostics_.error("E0215", e.index->span,
                               "index " + std::to_string(*constant) + " is out of bounds for `" + base.str() + "`");
        }
        return Type{base.element};
    }

    static std::optional<std::int64_t> constant_index(const Expr& e) {
        const Expr* inner = &e;
        bool negative = false;
        if (e.kind == ExprKind::Unary && static_cast<const UnaryExpr&>(e).op == UnaryOp::Neg) {
            inner = static_cast<const UnaryExpr&>(e).operand.get();
            negative = true;
        }
        if (inner->kind != ExprKind::IntLit) return std::nullopt;
        const std::uint64_t magnitude = static_cast<const IntLitExpr&>(*inner).value;
        if (magnitude > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return std::nullopt;
        const auto result = static_cast<std::int64_t>(magnitude);
        return negative ? -result : result;
    }

    Type bad_element(SourceSpan span) {
        diagnostics_.error("E0104", span, "array elements must be `i64`, `f64` or `bool`");
        return Type::error();
    }

    Type array_literal(ArrayLitExpr& e) {
        Type element = Type::error();
        bool ok = true;
        for (auto& item : e.elements) {
            const Type type = value(*item);
            if (failed_or_never(type)) {
                ok = false;
            } else if (!type.is_scalar()) {
                bad_element(item->span);
                ok = false;
            } else if (element.kind == TypeKind::Error) {
                element = type;
            } else {
                ok = expect(*item, element) && ok;
            }
        }
        if (!ok) return Type::error();
        return Type::array(element.kind, static_cast<std::int64_t>(e.elements.size()));
    }

    Type if_expr(IfExpr& e) {
        value(*e.condition);
        expect(*e.condition, Type::boolean());
        const Type then_type = block(*e.then_block);
        if (!e.else_branch) {
            if (!failed_or_never(then_type) && then_type != Type::unit()) {
                diagnostics_.error("E0218", e.then_block->span, "`if` without `else` cannot produce a value")
                    .with_label("this is `" + then_type.str() + "`");
            }
            return e.condition->type.kind == TypeKind::Never ? Type::never() : Type::unit();
        }
        const Type else_type = value(*e.else_branch);
        if (e.condition->type.kind == TypeKind::Never) return Type::never();
        if (then_type.kind == TypeKind::Never) return else_type;
        if (else_type.kind == TypeKind::Never) return then_type;
        if (then_type.kind == TypeKind::Error || else_type.kind == TypeKind::Error) return Type::error();
        if (then_type != else_type) {
            diagnostics_.error("E0218", e.else_branch->span, "`if` and `else` have different types")
                .with_label("expected `" + then_type.str() + "`, found `" + else_type.str() + "`");
            return Type::error();
        }
        return then_type;
    }

    Program& program_;
    DiagnosticEngine& diagnostics_;
    std::unordered_map<std::string, FunctionDecl*> functions_;
    std::vector<std::unordered_map<std::string, LocalId>> scopes_;
    std::vector<bool> loops_;  ///< One entry per enclosing loop: has it a `break`?
    FunctionDecl* current_ = nullptr;
    std::int64_t array_slots_ = 0;
};

}  // namespace

bool analyze(ast::Program& program, DiagnosticEngine& diagnostics) { return Analyzer(program, diagnostics).run(); }

}  // namespace forge
