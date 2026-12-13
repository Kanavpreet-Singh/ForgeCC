#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// Target-independent three-address code. Every instruction that produces a
/// value defines a fresh virtual register, exactly once. Mutable variables are
/// stack slots until `mem2reg` promotes them.
namespace forge::ir {

using Reg = std::uint32_t;  ///< 0 means "no register".
using BlockId = std::uint32_t;

enum class Type { Void, I64, F64, Bool, Ptr };

struct Value {
    enum class Kind { None, Register, Int, Float };

    Kind kind = Kind::None;
    Type type = Type::Void;
    Reg reg = 0;
    std::int64_t i = 0;  ///< Integer and boolean constants.
    double f = 0.0;

    [[nodiscard]] static Value reg_of(Reg r, Type t) { return {Kind::Register, t, r, 0, 0.0}; }
    [[nodiscard]] static Value int_const(std::int64_t v) { return {Kind::Int, Type::I64, 0, v, 0.0}; }
    [[nodiscard]] static Value bool_const(bool v) { return {Kind::Int, Type::Bool, 0, v ? 1 : 0, 0.0}; }
    [[nodiscard]] static Value float_const(double v) { return {Kind::Float, Type::F64, 0, 0, v}; }

    [[nodiscard]] bool is_reg() const { return kind == Kind::Register; }
    [[nodiscard]] bool is_int() const { return kind == Kind::Int; }
    [[nodiscard]] bool is_float() const { return kind == Kind::Float; }
    [[nodiscard]] bool is_const() const { return is_int() || is_float(); }

    /// Identity of operands. Floats compare by bit pattern, so -0.0 != 0.0.
    [[nodiscard]] bool same(const Value& other) const;
};

enum class Opcode {
    // i64 arithmetic
    Add, Sub, Mul, Div, Rem, And, Or, Xor, Shl, Shr, Neg,
    // f64 arithmetic
    FAdd, FSub, FMul, FDiv, FNeg,
    Not,  ///< bool
    // Comparisons of two i64, f64 or bool operands; result is bool.
    CmpEq, CmpNe, CmpLt, CmpLe, CmpGt, CmpGe,
    IntToFloat, FloatToInt, BoolToInt,
    // Memory. `imm` is the slot count of Alloca; each slot is 8 bytes.
    Alloca, Load, Store, ElemAddr,
    BoundsCheck,  ///< Traps unless 0 <= args[0] < imm.
    Call, Print,
    Phi,  ///< args[i] is taken when control arrives from blocks[i].
    Br, CondBr, Ret, Unreachable,
};

[[nodiscard]] const char* name_of(Opcode op);
[[nodiscard]] const char* name_of(Type type);

struct Instr {
    Opcode op = Opcode::Unreachable;
    Type type = Type::Void;  ///< Result type.
    Reg dest = 0;
    std::vector<Value> args;
    std::vector<BlockId> blocks;  ///< Branch targets or phi predecessors.
    std::string callee;
    std::int64_t imm = 0;

    [[nodiscard]] bool is_terminator() const {
        return op == Opcode::Br || op == Opcode::CondBr || op == Opcode::Ret || op == Opcode::Unreachable;
    }
    /// True when the instruction must stay even if its result is unused.
    [[nodiscard]] bool has_side_effects() const;
    /// Value of `dest` as an operand.
    [[nodiscard]] Value result() const { return Value::reg_of(dest, type); }
};

struct Block {
    std::vector<Instr> instrs;

    [[nodiscard]] const Instr& terminator() const { return instrs.back(); }
    [[nodiscard]] Instr& terminator() { return instrs.back(); }
};

struct Param {
    Reg reg = 0;
    Type type = Type::Void;
};

struct Function {
    std::string name;
    std::vector<Param> params;
    Type return_type = Type::Void;
    std::vector<Block> blocks;  ///< blocks[0] is the entry.
    Reg next_reg = 1;

    [[nodiscard]] Reg new_reg() { return next_reg++; }
};

struct Module {
    std::vector<Function> functions;
};

[[nodiscard]] std::string to_string(const Instr& instr);
[[nodiscard]] std::string to_string(const Function& fn);
[[nodiscard]] std::string to_string(const Module& module);
/// Graphviz rendering of every function's control flow graph.
[[nodiscard]] std::string to_dot(const Module& module);

}  // namespace forge::ir
