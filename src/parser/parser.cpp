#include "forge/parser/parser.hpp"

#include <optional>
#include <string>

namespace forge {
namespace {

using K = TokenKind;
using namespace ast;

/// Thrown after a syntax error has been reported, to unwind to a recovery point.
struct ParseError {};

/// Bounds recursion so that pathological input cannot overflow the stack.
constexpr int kMaxDepth = 256;

struct BinaryInfo {
    BinaryOp op;
    int precedence;
};

std::optional<BinaryInfo> binary_info(K kind) {
    switch (kind) {
        case K::PipePipe: return {{BinaryOp::Or, 1}};
        case K::AmpAmp: return {{BinaryOp::And, 2}};
        case K::EqualEqual: return {{BinaryOp::Eq, 3}};
        case K::BangEqual: return {{BinaryOp::Ne, 3}};
        case K::Less: return {{BinaryOp::Lt, 3}};
        case K::LessEqual: return {{BinaryOp::Le, 3}};
        case K::Greater: return {{BinaryOp::Gt, 3}};
        case K::GreaterEqual: return {{BinaryOp::Ge, 3}};
        case K::Pipe: return {{BinaryOp::BitOr, 4}};
        case K::Caret: return {{BinaryOp::BitXor, 5}};
        case K::Amp: return {{BinaryOp::BitAnd, 6}};
        case K::Shl: return {{BinaryOp::Shl, 7}};
        case K::Shr: return {{BinaryOp::Shr, 7}};
        case K::Plus: return {{BinaryOp::Add, 8}};
        case K::Minus: return {{BinaryOp::Sub, 8}};
        case K::Star: return {{BinaryOp::Mul, 9}};
        case K::Slash: return {{BinaryOp::Div, 9}};
        case K::Percent: return {{BinaryOp::Rem, 9}};
        default: return std::nullopt;
    }
}

constexpr int kComparisonPrecedence = 3;

std::optional<BinaryOp> compound_op(K kind) {
    switch (kind) {
        case K::PlusAssign: return BinaryOp::Add;
        case K::MinusAssign: return BinaryOp::Sub;
        case K::StarAssign: return BinaryOp::Mul;
        case K::SlashAssign: return BinaryOp::Div;
        case K::PercentAssign: return BinaryOp::Rem;
        default: return std::nullopt;
    }
}

class Parser {
public:
    Parser(const std::vector<Token>& tokens, const SourceFile& file, DiagnosticEngine& diagnostics)
        : tokens_(tokens), file_(file), diagnostics_(diagnostics) {}

    Program run() {
        Program program;
        while (!check(K::EndOfFile)) {
            try {
                program.functions.push_back(function());
            } catch (const ParseError&) {
                skip_to_function();
            }
        }
        return program;
    }

private:
    // ---- token helpers ---------------------------------------------------

    [[nodiscard]] const Token& peek() const { return tokens_[pos_]; }
    [[nodiscard]] bool check(K kind) const { return peek().kind == kind; }
    const Token& advance() {
        const Token& token = tokens_[pos_];
        if (token.kind != K::EndOfFile) ++pos_;
        previous_end_ = token.span.end;
        return token;
    }
    bool match(K kind) {
        if (!check(kind)) return false;
        advance();
        return true;
    }

    [[nodiscard]] std::string found() const {
        if (check(K::EndOfFile)) return "end of file";
        return "`" + std::string(file_.slice(peek().span)) + "`";
    }

    [[noreturn]] void fail(const char* code, SourceSpan span, std::string message, std::string help = {}) {
        diagnostics_.error(code, span, std::move(message)).with_help(std::move(help));
        throw ParseError{};
    }

    const Token& expect(K kind, const char* context) {
        if (check(kind)) return advance();
        // A missing `;` is clearest when pointed at the end of the previous token.
        const SourceSpan span = kind == K::Semicolon ? SourceSpan{previous_end_, previous_end_ + 1} : peek().span;
        fail("E0100", span, "expected " + std::string(describe(kind)) + " " + context + ", found " + found());
    }

    /// Source range from `begin` to the last consumed token.
    [[nodiscard]] SourceSpan since(SourceSpan begin) const { return {begin.begin, previous_end_}; }

    struct Depth {
        explicit Depth(Parser& p) : parser(p) {
            if (++parser.depth_ > kMaxDepth) {
                --parser.depth_;
                parser.fail("E0106", parser.peek().span, "code is nested too deeply");
            }
        }
        Depth(const Depth&) = delete;
        Depth& operator=(const Depth&) = delete;
        ~Depth() { --parser.depth_; }
        Parser& parser;
    };

    // ---- recovery --------------------------------------------------------

    void skip_to_function() {
        while (!check(K::EndOfFile) && !check(K::KwFn)) advance();
    }

    /// Skips the rest of a broken statement, stepping over nested braces.
    void skip_statement() {
        int braces = 0;
        while (!check(K::EndOfFile) && !check(K::KwFn)) {
            if (check(K::LBrace)) {
                ++braces;
            } else if (check(K::RBrace)) {
                if (braces == 0) return;
                if (--braces == 0) {
                    advance();
                    return;
                }
            } else if (check(K::Semicolon) && braces == 0) {
                advance();
                return;
            }
            advance();
        }
    }

    // ---- declarations ----------------------------------------------------

    std::unique_ptr<FunctionDecl> function() {
        expect(K::KwFn, "to start a function");
        auto fn = std::make_unique<FunctionDecl>();
        const Token& name = expect(K::Identifier, "as the function name");
        fn->name = std::string(name.text);
        fn->name_span = name.span;

        expect(K::LParen, "after the function name");
        while (!check(K::RParen)) {
            Param param;
            const SourceSpan start = peek().span;
            param.is_mutable = match(K::KwMut);
            param.name = std::string(expect(K::Identifier, "as a parameter name").text);
            expect(K::Colon, "after the parameter name");
            param.type = type();
            param.span = since(start);
            fn->params.push_back(std::move(param));
            if (!match(K::Comma)) break;
        }
        expect(K::RParen, "after the parameters");

        fn->return_type = Type::unit();
        fn->return_span = fn->name_span;
        if (match(K::Arrow)) {
            const SourceSpan start = peek().span;
            fn->return_type = type();
            fn->return_span = since(start);
        }
        fn->body = block();
        return fn;
    }

    Type type() {
        if (check(K::LBracket)) {
            const SourceSpan start = advance().span;
            const Type element = type();
            expect(K::Semicolon, "between the element type and the length");
            const Token& length = expect(K::IntLiteral, "as the array length");
            expect(K::RBracket, "to close the array type");
            if (!element.is_scalar()) {
                fail("E0104", since(start), "array elements must be `i64`, `f64` or `bool`");
            }
            return Type::array(element.kind, array_length(length));
        }
        const Token& name = expect(K::Identifier, "as a type");
        if (name.text == "i64") return Type::i64();
        if (name.text == "f64") return Type::f64();
        if (name.text == "bool") return Type::boolean();
        fail("E0103", name.span, "unknown type `" + std::string(name.text) + "`", "the types are i64, f64 and bool");
    }

    /// Arrays live on the stack, so their length is limited to keep frames sane.
    std::int64_t array_length(const Token& token) {
        constexpr std::uint64_t kMaxLength = 1u << 20;
        if (token.int_value == 0 || token.int_value > kMaxLength) {
            fail("E0105", token.span, "array length must be between 1 and " + std::to_string(kMaxLength));
        }
        return static_cast<std::int64_t>(token.int_value);
    }

    // ---- statements ------------------------------------------------------

    BlockPtr block() {
        const Depth depth(*this);
        const SourceSpan start = peek().span;
        expect(K::LBrace, "to open a block");
        auto result = std::make_unique<BlockExpr>(start);
        while (!check(K::RBrace)) {
            if (check(K::EndOfFile) || check(K::KwFn)) {
                fail("E0100", peek().span, "expected `}` to close this block, found " + found());
            }
            try {
                statement(*result);
            } catch (const ParseError&) {
                skip_statement();
            }
        }
        advance();
        result->span = since(start);
        return result;
    }

    void statement(BlockExpr& into) {
        const SourceSpan start = peek().span;
        auto add = [&](StmtPtr s) { into.statements.push_back(std::move(s)); };

        switch (peek().kind) {
            case K::KwLet: return add(let_statement());
            case K::KwWhile: return add(while_statement());
            case K::KwFor: return add(for_statement());
            case K::KwReturn: {
                advance();
                ExprPtr value;
                if (!check(K::Semicolon) && !check(K::RBrace)) value = expression();
                if (!check(K::RBrace)) expect(K::Semicolon, "after `return`");
                return add(std::make_unique<ReturnStmt>(since(start), std::move(value)));
            }
            case K::KwBreak:
                advance();
                expect(K::Semicolon, "after `break`");
                return add(std::make_unique<BreakStmt>(since(start)));
            case K::KwContinue:
                advance();
                expect(K::Semicolon, "after `continue`");
                return add(std::make_unique<ContinueStmt>(since(start)));
            case K::KwIf:
            case K::LBrace: {
                // As in Rust, `if` and blocks end a statement without needing `;`.
                ExprPtr value = check(K::KwIf) ? if_expression() : ExprPtr(block());
                if (check(K::RBrace)) {
                    into.tail = std::move(value);
                    return;
                }
                match(K::Semicolon);
                return add(std::make_unique<ExprStmt>(since(start), std::move(value)));
            }
            default: break;
        }

        ExprPtr value = expression();
        const std::optional<BinaryOp> compound = compound_op(peek().kind);
        if (check(K::Assign) || compound) {
            advance();
            if (value->kind != ExprKind::Name && value->kind != ExprKind::Index) {
                fail("E0102", value->span, "cannot assign to this expression",
                     "only variables and array elements can be assigned");
            }
            auto op = compound ? std::make_unique<BinaryOp>(*compound) : nullptr;
            ExprPtr source = expression();
            expect(K::Semicolon, "after the assignment");
            return add(std::make_unique<AssignStmt>(since(start), std::move(value), std::move(op), std::move(source)));
        }
        if (check(K::RBrace)) {
            into.tail = std::move(value);
            return;
        }
        expect(K::Semicolon, "after the expression");
        add(std::make_unique<ExprStmt>(since(start), std::move(value)));
    }

    StmtPtr let_statement() {
        const SourceSpan start = advance().span;
        const bool is_mutable = match(K::KwMut);
        const Token& name = expect(K::Identifier, "as the variable name");
        std::unique_ptr<Type> declared;
        if (match(K::Colon)) declared = std::make_unique<Type>(type());
        expect(K::Assign, "because every variable must be initialised");
        ExprPtr value = expression();
        expect(K::Semicolon, "after the declaration");
        return std::make_unique<LetStmt>(since(start), std::string(name.text), name.span, is_mutable,
                                         std::move(declared), std::move(value));
    }

    StmtPtr while_statement() {
        const SourceSpan start = advance().span;
        ExprPtr condition = expression();
        BlockPtr body = block();
        return std::make_unique<WhileStmt>(since(start), std::move(condition), std::move(body));
    }

    StmtPtr for_statement() {
        const SourceSpan start = advance().span;
        const Token& name = expect(K::Identifier, "as the loop variable");
        expect(K::KwIn, "after the loop variable");
        ExprPtr from = expression();
        expect(K::DotDot, "between the range bounds");
        ExprPtr to = expression();
        BlockPtr body = block();
        return std::make_unique<ForStmt>(since(start), std::string(name.text), name.span, std::move(from),
                                         std::move(to), std::move(body));
    }

    // ---- expressions -----------------------------------------------------

    ExprPtr expression(int min_precedence = 1) {
        const Depth depth(*this);
        ExprPtr lhs = cast_expression();
        int chain = 0;
        while (const auto info = binary_info(peek().kind)) {
            if (info->precedence < min_precedence) break;
            // A long chain builds a deep tree, which later passes walk recursively.
            if (++chain > kMaxDepth * 4) fail("E0106", peek().span, "expression is too long");
            advance();
            ExprPtr rhs = expression(info->precedence + 1);
            const SourceSpan span = SourceSpan::join(lhs->span, rhs->span);
            lhs = std::make_unique<BinaryExpr>(span, info->op, std::move(lhs), std::move(rhs));
            if (info->precedence == kComparisonPrecedence) {
                const auto next = binary_info(peek().kind);
                if (next && next->precedence == kComparisonPrecedence) {
                    fail("E0107", peek().span, "comparison operators cannot be chained",
                         "combine two comparisons with `&&`");
                }
            }
        }
        return lhs;
    }

    ExprPtr cast_expression() {
        ExprPtr value = unary_expression();
        while (match(K::KwAs)) {
            const Type target = type();
            const SourceSpan span = since(value->span);
            value = std::make_unique<CastExpr>(span, std::move(value), target);
        }
        return value;
    }

    ExprPtr unary_expression() {
        if (check(K::Minus) || check(K::Bang)) {
            const Depth depth(*this);
            const Token& op = advance();
            ExprPtr operand = unary_expression();
            const SourceSpan span = SourceSpan::join(op.span, operand->span);
            return std::make_unique<UnaryExpr>(span, op.kind == K::Minus ? UnaryOp::Neg : UnaryOp::Not,
                                               std::move(operand));
        }
        return postfix_expression();
    }

    ExprPtr postfix_expression() {
        ExprPtr value = primary();
        while (match(K::LBracket)) {
            ExprPtr index = expression();
            expect(K::RBracket, "after the index");
            const SourceSpan span = since(value->span);
            value = std::make_unique<IndexExpr>(span, std::move(value), std::move(index));
        }
        return value;
    }

    ExprPtr primary() {
        const Token& token = peek();
        switch (token.kind) {
            case K::IntLiteral: advance(); return std::make_unique<IntLitExpr>(token.span, token.int_value);
            case K::FloatLiteral: advance(); return std::make_unique<FloatLitExpr>(token.span, token.float_value);
            case K::KwTrue:
            case K::KwFalse: advance(); return std::make_unique<BoolLitExpr>(token.span, token.kind == K::KwTrue);
            case K::LBracket: return array_expression();
            case K::KwIf: return if_expression();
            case K::LBrace: return block();
            case K::LParen: {
                advance();
                ExprPtr inner = expression();
                expect(K::RParen, "to close the parenthesis");
                return inner;
            }
            case K::Identifier: {
                advance();
                if (!match(K::LParen)) return std::make_unique<NameExpr>(token.span, std::string(token.text));
                std::vector<ExprPtr> args;
                while (!check(K::RParen)) {
                    args.push_back(expression());
                    if (!match(K::Comma)) break;
                }
                expect(K::RParen, "after the arguments");
                return std::make_unique<CallExpr>(since(token.span), std::string(token.text), token.span,
                                                  std::move(args));
            }
            default: fail("E0101", token.span, "expected an expression, found " + found());
        }
    }

    ExprPtr array_expression() {
        const SourceSpan start = advance().span;
        std::vector<ExprPtr> elements;
        if (check(K::RBracket)) fail("E0105", peek().span, "arrays cannot be empty");
        elements.push_back(expression());
        if (match(K::Semicolon)) {
            const Token& count = expect(K::IntLiteral, "as the repeat count");
            expect(K::RBracket, "to close the array");
            const auto length = static_cast<std::uint64_t>(array_length(count));
            return std::make_unique<ArrayRepeatExpr>(since(start), std::move(elements.front()), length);
        }
        while (match(K::Comma) && !check(K::RBracket)) elements.push_back(expression());
        expect(K::RBracket, "to close the array");
        return std::make_unique<ArrayLitExpr>(since(start), std::move(elements));
    }

    ExprPtr if_expression() {
        const Depth depth(*this);
        const SourceSpan start = advance().span;
        ExprPtr condition = expression();
        BlockPtr then_block = block();
        ExprPtr otherwise;
        if (match(K::KwElse)) {
            otherwise = check(K::KwIf) ? if_expression() : ExprPtr(block());
        }
        return std::make_unique<IfExpr>(since(start), std::move(condition), std::move(then_block),
                                        std::move(otherwise));
    }

    const std::vector<Token>& tokens_;
    const SourceFile& file_;
    DiagnosticEngine& diagnostics_;
    std::size_t pos_ = 0;
    std::uint32_t previous_end_ = 0;
    int depth_ = 0;
};

}  // namespace

ast::Program parse(const std::vector<Token>& tokens, const SourceFile& file, DiagnosticEngine& diagnostics) {
    return Parser(tokens, file, diagnostics).run();
}

}  // namespace forge
