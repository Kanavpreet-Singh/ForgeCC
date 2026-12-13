#pragma once

#include <memory>
#include <string>
#include <vector>

#include "forge/ast/type.hpp"
#include "forge/support/source.hpp"

namespace forge::ast {

/// Index into FunctionDecl::locals, assigned by semantic analysis.
using LocalId = std::int32_t;
inline constexpr LocalId kNoLocal = -1;

enum class ExprKind { IntLit, FloatLit, BoolLit, Name, Unary, Binary, Cast, Call, Index, ArrayLit, ArrayRepeat, If, Block };
enum class StmtKind { Let, Assign, Expr, Return, While, For, Break, Continue };

enum class UnaryOp { Neg, Not };
enum class BinaryOp { Add, Sub, Mul, Div, Rem, Eq, Ne, Lt, Le, Gt, Ge, And, Or, BitAnd, BitOr, BitXor, Shl, Shr };

struct Expr {
    Expr(ExprKind k, SourceSpan s) : kind(k), span(s) {}
    Expr(const Expr&) = delete;
    Expr& operator=(const Expr&) = delete;
    virtual ~Expr() = default;

    ExprKind kind;
    SourceSpan span;
    Type type;  ///< Filled in by semantic analysis.
};
using ExprPtr = std::unique_ptr<Expr>;

struct Stmt {
    Stmt(StmtKind k, SourceSpan s) : kind(k), span(s) {}
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;
    virtual ~Stmt() = default;

    StmtKind kind;
    SourceSpan span;
};
using StmtPtr = std::unique_ptr<Stmt>;

struct IntLitExpr final : Expr {
    IntLitExpr(SourceSpan s, std::uint64_t v) : Expr(ExprKind::IntLit, s), value(v) {}
    std::uint64_t value;  ///< Magnitude; a leading minus is a UnaryExpr.
};

struct FloatLitExpr final : Expr {
    FloatLitExpr(SourceSpan s, double v) : Expr(ExprKind::FloatLit, s), value(v) {}
    double value;
};

struct BoolLitExpr final : Expr {
    BoolLitExpr(SourceSpan s, bool v) : Expr(ExprKind::BoolLit, s), value(v) {}
    bool value;
};

struct NameExpr final : Expr {
    NameExpr(SourceSpan s, std::string n) : Expr(ExprKind::Name, s), name(std::move(n)) {}
    std::string name;
    LocalId local = kNoLocal;
};

struct UnaryExpr final : Expr {
    UnaryExpr(SourceSpan s, UnaryOp o, ExprPtr e) : Expr(ExprKind::Unary, s), op(o), operand(std::move(e)) {}
    UnaryOp op;
    ExprPtr operand;
};

struct BinaryExpr final : Expr {
    BinaryExpr(SourceSpan s, BinaryOp o, ExprPtr l, ExprPtr r)
        : Expr(ExprKind::Binary, s), op(o), lhs(std::move(l)), rhs(std::move(r)) {}
    BinaryOp op;
    ExprPtr lhs;
    ExprPtr rhs;
};

struct CastExpr final : Expr {
    CastExpr(SourceSpan s, ExprPtr e, Type t) : Expr(ExprKind::Cast, s), operand(std::move(e)), target(t) {}
    ExprPtr operand;
    Type target;
};

struct CallExpr final : Expr {
    CallExpr(SourceSpan s, std::string name, SourceSpan name_at, std::vector<ExprPtr> a)
        : Expr(ExprKind::Call, s), callee(std::move(name)), callee_span(name_at), args(std::move(a)) {}
    std::string callee;
    SourceSpan callee_span;
    std::vector<ExprPtr> args;
};

struct IndexExpr final : Expr {
    IndexExpr(SourceSpan s, ExprPtr b, ExprPtr i) : Expr(ExprKind::Index, s), base(std::move(b)), index(std::move(i)) {}
    ExprPtr base;
    ExprPtr index;
};

struct ArrayLitExpr final : Expr {
    ArrayLitExpr(SourceSpan s, std::vector<ExprPtr> e) : Expr(ExprKind::ArrayLit, s), elements(std::move(e)) {}
    std::vector<ExprPtr> elements;
};

struct ArrayRepeatExpr final : Expr {
    ArrayRepeatExpr(SourceSpan s, ExprPtr v, std::uint64_t n)
        : Expr(ExprKind::ArrayRepeat, s), value(std::move(v)), count(n) {}
    ExprPtr value;
    std::uint64_t count;
};

struct BlockExpr final : Expr {
    explicit BlockExpr(SourceSpan s) : Expr(ExprKind::Block, s) {}
    std::vector<StmtPtr> statements;
    ExprPtr tail;  ///< May be null.
};
using BlockPtr = std::unique_ptr<BlockExpr>;

struct IfExpr final : Expr {
    IfExpr(SourceSpan s, ExprPtr c, BlockPtr t, ExprPtr e)
        : Expr(ExprKind::If, s), condition(std::move(c)), then_block(std::move(t)), else_branch(std::move(e)) {}
    ExprPtr condition;
    BlockPtr then_block;
    ExprPtr else_branch;  ///< Null, a BlockExpr or another IfExpr.
};

struct LetStmt final : Stmt {
    LetStmt(SourceSpan s, std::string n, SourceSpan name_at, bool m, std::unique_ptr<Type> t, ExprPtr v)
        : Stmt(StmtKind::Let, s), name(std::move(n)), name_span(name_at), is_mutable(m),
          declared_type(std::move(t)), value(std::move(v)) {}
    std::string name;
    SourceSpan name_span;
    bool is_mutable;
    std::unique_ptr<Type> declared_type;  ///< Null when inferred.
    ExprPtr value;
    LocalId local = kNoLocal;
};

struct AssignStmt final : Stmt {
    AssignStmt(SourceSpan s, ExprPtr p, std::unique_ptr<BinaryOp> o, ExprPtr v)
        : Stmt(StmtKind::Assign, s), place(std::move(p)), op(std::move(o)), value(std::move(v)) {}
    ExprPtr place;                 ///< NameExpr or IndexExpr.
    std::unique_ptr<BinaryOp> op;  ///< Set for compound assignment such as `+=`.
    ExprPtr value;
};

struct ExprStmt final : Stmt {
    ExprStmt(SourceSpan s, ExprPtr e) : Stmt(StmtKind::Expr, s), expr(std::move(e)) {}
    ExprPtr expr;
};

struct ReturnStmt final : Stmt {
    ReturnStmt(SourceSpan s, ExprPtr v) : Stmt(StmtKind::Return, s), value(std::move(v)) {}
    ExprPtr value;  ///< May be null.
};

struct WhileStmt final : Stmt {
    WhileStmt(SourceSpan s, ExprPtr c, BlockPtr b) : Stmt(StmtKind::While, s), condition(std::move(c)), body(std::move(b)) {}
    ExprPtr condition;
    BlockPtr body;
};

struct ForStmt final : Stmt {
    ForStmt(SourceSpan s, std::string n, SourceSpan name_at, ExprPtr from, ExprPtr to, BlockPtr b)
        : Stmt(StmtKind::For, s), name(std::move(n)), name_span(name_at), begin(std::move(from)), end(std::move(to)),
          body(std::move(b)) {}
    std::string name;
    SourceSpan name_span;
    ExprPtr begin;
    ExprPtr end;  ///< Exclusive bound, evaluated once.
    BlockPtr body;
    LocalId local = kNoLocal;
};

struct BreakStmt final : Stmt {
    explicit BreakStmt(SourceSpan s) : Stmt(StmtKind::Break, s) {}
};

struct ContinueStmt final : Stmt {
    explicit ContinueStmt(SourceSpan s) : Stmt(StmtKind::Continue, s) {}
};

struct Param {
    std::string name;
    SourceSpan span;
    bool is_mutable = false;
    Type type;
};

struct Local {
    std::string name;
    Type type;
    bool is_mutable = false;
    bool is_param = false;
};

struct FunctionDecl {
    std::string name;
    SourceSpan name_span;
    std::vector<Param> params;
    Type return_type;
    SourceSpan return_span;
    BlockPtr body;
    std::vector<Local> locals;  ///< Filled in by semantic analysis; parameters come first.
};

struct Program {
    std::vector<std::unique_ptr<FunctionDecl>> functions;
};

/// Indented tree used by `--dump-ast`.
[[nodiscard]] std::string dump(const Program& program);

}  // namespace forge::ast
