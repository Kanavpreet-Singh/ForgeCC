#include <cstdio>

#include "forge/ast/ast.hpp"

namespace forge::ast {
namespace {

const char* spelling(BinaryOp op) {
    static constexpr const char* names[] = {"+",  "-",  "*", "/",  "%", "==", "!=", "<",  "<=",
                                            ">",  ">=", "&&", "||", "&", "|",  "^",  "<<", ">>"};
    return names[static_cast<int>(op)];
}

class Printer {
public:
    std::string run(const Program& program) {
        for (const auto& fn : program.functions) function(*fn);
        return out_;
    }

private:
    void line(const std::string& text) { out_ += std::string(depth_ * 2, ' ') + text + "\n"; }
    struct Indent {
        explicit Indent(int& d) : depth(d) { ++depth; }
        Indent(const Indent&) = delete;
        Indent& operator=(const Indent&) = delete;
        ~Indent() { --depth; }
        int& depth;
    };

    void function(const FunctionDecl& fn) {
        std::string header = "fn " + fn.name + "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            const Param& p = fn.params[i];
            header += (i ? ", " : "") + std::string(p.is_mutable ? "mut " : "") + p.name + ": " + p.type.str();
        }
        line(header + ") -> " + fn.return_type.str());
        const Indent indent(depth_);
        expr(*fn.body);
    }

    void stmt(const Stmt& s) {
        switch (s.kind) {
            case StmtKind::Let: {
                const auto& let = static_cast<const LetStmt&>(s);
                std::string text = std::string("let ") + (let.is_mutable ? "mut " : "") + let.name;
                if (let.declared_type) text += ": " + let.declared_type->str();
                line(text);
                const Indent indent(depth_);
                expr(*let.value);
                break;
            }
            case StmtKind::Assign: {
                const auto& assign = static_cast<const AssignStmt&>(s);
                line(assign.op ? "assign " + std::string(spelling(*assign.op)) + "=" : "assign");
                const Indent indent(depth_);
                expr(*assign.place);
                expr(*assign.value);
                break;
            }
            case StmtKind::Expr: {
                line("expr");
                const Indent indent(depth_);
                expr(*static_cast<const ExprStmt&>(s).expr);
                break;
            }
            case StmtKind::Return: {
                line("return");
                const Indent indent(depth_);
                if (const auto& value = static_cast<const ReturnStmt&>(s).value) expr(*value);
                break;
            }
            case StmtKind::While: {
                const auto& loop = static_cast<const WhileStmt&>(s);
                line("while");
                const Indent indent(depth_);
                expr(*loop.condition);
                expr(*loop.body);
                break;
            }
            case StmtKind::For: {
                const auto& loop = static_cast<const ForStmt&>(s);
                line("for " + loop.name);
                const Indent indent(depth_);
                expr(*loop.begin);
                expr(*loop.end);
                expr(*loop.body);
                break;
            }
            case StmtKind::Break: line("break"); break;
            case StmtKind::Continue: line("continue"); break;
        }
    }

    void expr(const Expr& e) {
        switch (e.kind) {
            case ExprKind::IntLit: line("int " + std::to_string(static_cast<const IntLitExpr&>(e).value)); break;
            case ExprKind::FloatLit: {
                char buffer[32];
                std::snprintf(buffer, sizeof buffer, "%g", static_cast<const FloatLitExpr&>(e).value);
                line(std::string("float ") + buffer);
                break;
            }
            case ExprKind::BoolLit: line(static_cast<const BoolLitExpr&>(e).value ? "bool true" : "bool false"); break;
            case ExprKind::Name: line("name " + static_cast<const NameExpr&>(e).name); break;
            case ExprKind::Unary: {
                const auto& unary = static_cast<const UnaryExpr&>(e);
                line(unary.op == UnaryOp::Neg ? "unary -" : "unary !");
                const Indent indent(depth_);
                expr(*unary.operand);
                break;
            }
            case ExprKind::Binary: {
                const auto& binary = static_cast<const BinaryExpr&>(e);
                line(std::string("binary ") + spelling(binary.op));
                const Indent indent(depth_);
                expr(*binary.lhs);
                expr(*binary.rhs);
                break;
            }
            case ExprKind::Cast: {
                const auto& cast = static_cast<const CastExpr&>(e);
                line("cast " + cast.target.str());
                const Indent indent(depth_);
                expr(*cast.operand);
                break;
            }
            case ExprKind::Call: {
                const auto& call = static_cast<const CallExpr&>(e);
                line("call " + call.callee);
                const Indent indent(depth_);
                for (const auto& arg : call.args) expr(*arg);
                break;
            }
            case ExprKind::Index: {
                const auto& index = static_cast<const IndexExpr&>(e);
                line("index");
                const Indent indent(depth_);
                expr(*index.base);
                expr(*index.index);
                break;
            }
            case ExprKind::ArrayLit: {
                line("array");
                const Indent indent(depth_);
                for (const auto& element : static_cast<const ArrayLitExpr&>(e).elements) expr(*element);
                break;
            }
            case ExprKind::ArrayRepeat: {
                const auto& repeat = static_cast<const ArrayRepeatExpr&>(e);
                line("array repeat " + std::to_string(repeat.count));
                const Indent indent(depth_);
                expr(*repeat.value);
                break;
            }
            case ExprKind::If: {
                const auto& branch = static_cast<const IfExpr&>(e);
                line("if");
                const Indent indent(depth_);
                expr(*branch.condition);
                expr(*branch.then_block);
                if (branch.else_branch) {
                    line("else");
                    expr(*branch.else_branch);
                }
                break;
            }
            case ExprKind::Block: {
                const auto& block = static_cast<const BlockExpr&>(e);
                line("block");
                const Indent indent(depth_);
                for (const auto& s : block.statements) stmt(*s);
                if (block.tail) {
                    line("tail");
                    const Indent tail(depth_);
                    expr(*block.tail);
                }
                break;
            }
        }
    }

    std::string out_;
    int depth_ = 0;
};

}  // namespace

std::string dump(const Program& program) { return Printer().run(program); }

}  // namespace forge::ast
