#include "forge/ir/irgen.hpp"

#include <cassert>

#include "forge/ir/analysis.hpp"

namespace forge::ir {
namespace {

/// Arrays up to this length are initialised with straight-line stores.
constexpr std::uint64_t kMaxUnrolledInit = 8;

Type lower_type(forge::Type type) {
    switch (type.kind) {
        case TypeKind::I64: return Type::I64;
        case TypeKind::F64: return Type::F64;
        case TypeKind::Bool: return Type::Bool;
        case TypeKind::Array: return Type::Ptr;
        default: return Type::Void;
    }
}

Opcode arithmetic(ast::BinaryOp op, Type operands) {
    const bool is_float = operands == Type::F64;
    switch (op) {
        case ast::BinaryOp::Add: return is_float ? Opcode::FAdd : Opcode::Add;
        case ast::BinaryOp::Sub: return is_float ? Opcode::FSub : Opcode::Sub;
        case ast::BinaryOp::Mul: return is_float ? Opcode::FMul : Opcode::Mul;
        case ast::BinaryOp::Div: return is_float ? Opcode::FDiv : Opcode::Div;
        case ast::BinaryOp::Rem: return Opcode::Rem;
        case ast::BinaryOp::BitAnd: return Opcode::And;
        case ast::BinaryOp::BitOr: return Opcode::Or;
        case ast::BinaryOp::BitXor: return Opcode::Xor;
        case ast::BinaryOp::Shl: return Opcode::Shl;
        case ast::BinaryOp::Shr: return Opcode::Shr;
        case ast::BinaryOp::Eq: return Opcode::CmpEq;
        case ast::BinaryOp::Ne: return Opcode::CmpNe;
        case ast::BinaryOp::Lt: return Opcode::CmpLt;
        case ast::BinaryOp::Le: return Opcode::CmpLe;
        case ast::BinaryOp::Gt: return Opcode::CmpGt;
        case ast::BinaryOp::Ge: return Opcode::CmpGe;
        default: assert(false && "short-circuit operators have no opcode"); return Opcode::And;
    }
}

bool is_comparison(Opcode op) { return op >= Opcode::CmpEq && op <= Opcode::CmpGe; }

class FunctionLowering {
public:
    explicit FunctionLowering(const ast::FunctionDecl& decl) : decl_(decl) {}

    Function run() {
        fn_.name = decl_.name;
        fn_.return_type = lower_type(decl_.return_type);
        new_block();

        slots_.resize(decl_.locals.size());
        for (std::size_t i = 0; i < decl_.params.size(); ++i) {
            const Type type = lower_type(decl_.params[i].type);
            const Reg reg = fn_.new_reg();
            fn_.params.push_back({reg, type});
            if (type == Type::Ptr) {
                slots_[i] = Value::reg_of(reg, Type::Ptr);  // The caller's array.
            } else {
                slots_[i] = alloca_slots(1);
                store(slots_[i], Value::reg_of(reg, type));
            }
        }

        const Value result = block(*decl_.body);
        if (!terminated()) {
            if (fn_.return_type == Type::Void) {
                emit_void(Opcode::Ret, {});
            } else if (result.kind != Value::Kind::None) {
                emit_void(Opcode::Ret, {result});
            } else {
                emit_void(Opcode::Unreachable, {});
            }
        }
        // Stack slots belong to the entry block so loops do not grow the frame.
        auto& entry = fn_.blocks[0].instrs;
        entry.insert(entry.begin(), allocas_.begin(), allocas_.end());
        remove_unreachable_blocks(fn_);
        return std::move(fn_);
    }

private:
    // ---- emission --------------------------------------------------------

    BlockId new_block() {
        fn_.blocks.emplace_back();
        return static_cast<BlockId>(fn_.blocks.size() - 1);
    }

    [[nodiscard]] bool terminated() const {
        const auto& instrs = fn_.blocks[current_].instrs;
        return !instrs.empty() && instrs.back().is_terminator();
    }

    Instr& append(Instr in) {
        // Code after `return` or `break` goes to a block nothing jumps to.
        if (terminated()) current_ = new_block();
        fn_.blocks[current_].instrs.push_back(std::move(in));
        return fn_.blocks[current_].instrs.back();
    }

    Value emit(Opcode op, Type type, std::vector<Value> args, std::int64_t imm = 0) {
        Instr in;
        in.op = op;
        in.type = type;
        in.dest = fn_.new_reg();
        in.args = std::move(args);
        in.imm = imm;
        return append(std::move(in)).result();
    }

    void emit_void(Opcode op, std::vector<Value> args, std::int64_t imm = 0) {
        Instr in;
        in.op = op;
        in.args = std::move(args);
        in.imm = imm;
        append(std::move(in));
    }

    void jump(BlockId target) {
        if (terminated()) return;
        Instr in;
        in.op = Opcode::Br;
        in.blocks = {target};
        append(std::move(in));
    }

    void branch(Value condition, BlockId then_block, BlockId else_block) {
        Instr in;
        in.op = Opcode::CondBr;
        in.args = {condition};
        in.blocks = {then_block, else_block};
        append(std::move(in));
    }

    Value alloca_slots(std::int64_t count) {
        Instr in;
        in.op = Opcode::Alloca;
        in.type = Type::Ptr;
        in.dest = fn_.new_reg();
        in.imm = count;
        allocas_.push_back(in);
        return in.result();
    }

    void store(Value address, Value value) { emit_void(Opcode::Store, {address, value}); }
    Value load(Value address, Type type) { return emit(Opcode::Load, type, {address}); }

    // ---- statements ------------------------------------------------------

    /// Lowers a block and returns its tail value, or an empty Value.
    Value block(const ast::BlockExpr& b) {
        for (const auto& s : b.statements) statement(*s);
        return b.tail ? expr(*b.tail) : Value{};
    }

    void statement(const ast::Stmt& s) {
        switch (s.kind) {
            case ast::StmtKind::Let: let(static_cast<const ast::LetStmt&>(s)); break;
            case ast::StmtKind::Assign: assign(static_cast<const ast::AssignStmt&>(s)); break;
            case ast::StmtKind::Expr: expr(*static_cast<const ast::ExprStmt&>(s).expr); break;
            case ast::StmtKind::Return: {
                const auto& ret = static_cast<const ast::ReturnStmt&>(s);
                std::vector<Value> args;
                if (ret.value) {
                    const Value value = expr(*ret.value);
                    if (fn_.return_type != Type::Void) args.push_back(value);
                }
                if (!terminated()) emit_void(Opcode::Ret, std::move(args));
                break;
            }
            case ast::StmtKind::While: while_loop(static_cast<const ast::WhileStmt&>(s)); break;
            case ast::StmtKind::For: for_loop(static_cast<const ast::ForStmt&>(s)); break;
            case ast::StmtKind::Break: jump(loops_.back().exit); break;
            case ast::StmtKind::Continue: jump(loops_.back().next); break;
        }
    }

    void let(const ast::LetStmt& s) {
        const ast::Local& local = decl_.locals[static_cast<std::size_t>(s.local)];
        Value& slot = slots_[static_cast<std::size_t>(s.local)];
        if (!local.type.is_array()) {
            const Value value = expr(*s.value);
            slot = alloca_slots(1);
            store(slot, value);
            return;
        }
        slot = alloca_slots(local.type.length);
        const auto element = [&](std::uint64_t i) {
            return emit(Opcode::ElemAddr, Type::Ptr, {slot, Value::int_const(static_cast<std::int64_t>(i))});
        };
        if (s.value->kind == ast::ExprKind::ArrayLit) {
            const auto& literal = static_cast<const ast::ArrayLitExpr&>(*s.value);
            for (std::size_t i = 0; i < literal.elements.size(); ++i) {
                const Value value = expr(*literal.elements[i]);
                store(element(i), value);
            }
            return;
        }
        const auto& repeat = static_cast<const ast::ArrayRepeatExpr&>(*s.value);
        const Value value = expr(*repeat.value);
        if (repeat.count <= kMaxUnrolledInit) {
            for (std::uint64_t i = 0; i < repeat.count; ++i) store(element(i), value);
            return;
        }
        const Value counter = alloca_slots(1);
        store(counter, Value::int_const(0));
        const BlockId body = new_block();
        const BlockId done = new_block();
        jump(body);
        current_ = body;
        const Value i = load(counter, Type::I64);
        store(emit(Opcode::ElemAddr, Type::Ptr, {slot, i}), value);
        const Value next = emit(Opcode::Add, Type::I64, {i, Value::int_const(1)});
        store(counter, next);
        const Value count = Value::int_const(static_cast<std::int64_t>(repeat.count));
        branch(emit(Opcode::CmpLt, Type::Bool, {next, count}), body, done);
        current_ = done;
    }

    /// Address of `base[index]`, after checking the bounds.
    Value element_address(const ast::IndexExpr& e) {
        const auto& base = static_cast<const ast::NameExpr&>(*e.base);
        const Value index = expr(*e.index);
        emit_void(Opcode::BoundsCheck, {index}, e.base->type.length);
        return emit(Opcode::ElemAddr, Type::Ptr, {slots_[static_cast<std::size_t>(base.local)], index});
    }

    void assign(const ast::AssignStmt& s) {
        const Type type = lower_type(s.place->type);
        const Value address = s.place->kind == ast::ExprKind::Name
                                  ? slots_[static_cast<std::size_t>(static_cast<const ast::NameExpr&>(*s.place).local)]
                                  : element_address(static_cast<const ast::IndexExpr&>(*s.place));
        if (!s.op) {
            store(address, expr(*s.value));
            return;
        }
        const Value old = load(address, type);
        const Value rhs = expr(*s.value);
        store(address, emit(arithmetic(*s.op, type), type, {old, rhs}));
    }

    struct Loop {
        BlockId next;  ///< Target of `continue`.
        BlockId exit;  ///< Target of `break`.
    };

    void while_loop(const ast::WhileStmt& s) {
        const BlockId header = new_block();
        const BlockId body = new_block();
        const BlockId exit = new_block();
        jump(header);
        current_ = header;
        const Value condition = expr(*s.condition);
        branch(condition, body, exit);
        current_ = body;
        loops_.push_back({header, exit});
        block(*s.body);
        loops_.pop_back();
        jump(header);
        current_ = exit;
    }

    void for_loop(const ast::ForStmt& s) {
        const Value from = expr(*s.begin);
        const Value to = expr(*s.end);
        const Value counter = alloca_slots(1);
        slots_[static_cast<std::size_t>(s.local)] = counter;
        store(counter, from);

        const BlockId header = new_block();
        const BlockId body = new_block();
        const BlockId step = new_block();
        const BlockId exit = new_block();
        jump(header);
        current_ = header;
        branch(emit(Opcode::CmpLt, Type::Bool, {load(counter, Type::I64), to}), body, exit);
        current_ = body;
        loops_.push_back({step, exit});
        block(*s.body);
        loops_.pop_back();
        jump(step);
        current_ = step;
        store(counter, emit(Opcode::Add, Type::I64, {load(counter, Type::I64), Value::int_const(1)}));
        jump(header);
        current_ = exit;
    }

    // ---- expressions -----------------------------------------------------

    Value expr(const ast::Expr& e) {
        switch (e.kind) {
            case ast::ExprKind::IntLit:
                return Value::int_const(static_cast<std::int64_t>(static_cast<const ast::IntLitExpr&>(e).value));
            case ast::ExprKind::FloatLit: return Value::float_const(static_cast<const ast::FloatLitExpr&>(e).value);
            case ast::ExprKind::BoolLit: return Value::bool_const(static_cast<const ast::BoolLitExpr&>(e).value);
            case ast::ExprKind::Name: {
                const Value slot = slots_[static_cast<std::size_t>(static_cast<const ast::NameExpr&>(e).local)];
                return e.type.is_array() ? slot : load(slot, lower_type(e.type));
            }
            case ast::ExprKind::Unary: return unary(static_cast<const ast::UnaryExpr&>(e));
            case ast::ExprKind::Binary: return binary(static_cast<const ast::BinaryExpr&>(e));
            case ast::ExprKind::Cast: return cast(static_cast<const ast::CastExpr&>(e));
            case ast::ExprKind::Call: return call(static_cast<const ast::CallExpr&>(e));
            case ast::ExprKind::Index:
                return load(element_address(static_cast<const ast::IndexExpr&>(e)), lower_type(e.type));
            case ast::ExprKind::If: return if_expr(static_cast<const ast::IfExpr&>(e));
            case ast::ExprKind::Block: return block(static_cast<const ast::BlockExpr&>(e));
            case ast::ExprKind::ArrayLit:
            case ast::ExprKind::ArrayRepeat: break;
        }
        assert(false && "array expressions only appear in `let`");
        return {};
    }

    Value unary(const ast::UnaryExpr& e) {
        // Negative literals become constants so that -O0 does not negate at run time.
        if (e.op == ast::UnaryOp::Neg && e.operand->kind == ast::ExprKind::IntLit) {
            const std::uint64_t magnitude = static_cast<const ast::IntLitExpr&>(*e.operand).value;
            return Value::int_const(static_cast<std::int64_t>(0 - magnitude));
        }
        const Value operand = expr(*e.operand);
        if (e.op == ast::UnaryOp::Not) return emit(Opcode::Not, Type::Bool, {operand});
        if (operand.type == Type::F64) return emit(Opcode::FNeg, Type::F64, {operand});
        return emit(Opcode::Neg, Type::I64, {operand});
    }

    Value binary(const ast::BinaryExpr& e) {
        if (e.op == ast::BinaryOp::And || e.op == ast::BinaryOp::Or) return short_circuit(e);
        const Value lhs = expr(*e.lhs);
        const Value rhs = expr(*e.rhs);
        const Opcode op = arithmetic(e.op, lhs.type);
        return emit(op, is_comparison(op) ? Type::Bool : lhs.type, {lhs, rhs});
    }

    Value short_circuit(const ast::BinaryExpr& e) {
        const Value result = alloca_slots(1);
        const Value lhs = expr(*e.lhs);
        store(result, lhs);
        const BlockId rhs_block = new_block();
        const BlockId done = new_block();
        if (e.op == ast::BinaryOp::And) {
            branch(lhs, rhs_block, done);
        } else {
            branch(lhs, done, rhs_block);
        }
        current_ = rhs_block;
        store(result, expr(*e.rhs));
        jump(done);
        current_ = done;
        return load(result, Type::Bool);
    }

    Value cast(const ast::CastExpr& e) {
        const Value operand = expr(*e.operand);
        const Type target = lower_type(e.target);
        if (operand.type == target) return operand;
        if (operand.type == Type::Bool) return emit(Opcode::BoolToInt, Type::I64, {operand});
        return target == Type::F64 ? emit(Opcode::IntToFloat, Type::F64, {operand})
                                   : emit(Opcode::FloatToInt, Type::I64, {operand});
    }

    Value call(const ast::CallExpr& e) {
        std::vector<Value> args;
        args.reserve(e.args.size());
        for (const auto& arg : e.args) args.push_back(expr(*arg));
        if (e.callee == "print") {
            emit_void(Opcode::Print, std::move(args));
            return {};
        }
        Instr in;
        in.op = Opcode::Call;
        in.type = lower_type(e.type);
        in.callee = e.callee;
        in.args = std::move(args);
        if (in.type != Type::Void) in.dest = fn_.new_reg();
        const Instr& added = append(std::move(in));
        return added.dest != 0 ? added.result() : Value{};
    }

    Value if_expr(const ast::IfExpr& e) {
        const Type type = lower_type(e.type);
        const Value result = type == Type::Void ? Value{} : alloca_slots(1);
        const Value condition = expr(*e.condition);
        const BlockId then_block = new_block();
        const BlockId else_block = e.else_branch ? new_block() : 0;
        const BlockId done = new_block();
        branch(condition, then_block, e.else_branch ? else_block : done);

        const auto arm = [&](BlockId start, const ast::Expr& body) {
            current_ = start;
            const Value value = body.kind == ast::ExprKind::Block
                                    ? block(static_cast<const ast::BlockExpr&>(body))
                                    : expr(body);
            if (type != Type::Void && !terminated() && value.kind != Value::Kind::None) store(result, value);
            jump(done);
        };
        arm(then_block, *e.then_block);
        if (e.else_branch) arm(else_block, *e.else_branch);
        current_ = done;
        return type == Type::Void ? Value{} : load(result, type);
    }

    const ast::FunctionDecl& decl_;
    Function fn_;
    std::vector<Value> slots_;  ///< Address of each local, indexed by LocalId.
    std::vector<Instr> allocas_;
    std::vector<Loop> loops_;
    BlockId current_ = 0;
};

}  // namespace

Module lower(const ast::Program& program) {
    Module module;
    for (const auto& fn : program.functions) module.functions.push_back(FunctionLowering(*fn).run());
    return module;
}

}  // namespace forge::ir
