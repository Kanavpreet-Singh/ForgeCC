#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// x86-64 instructions over physical and virtual registers. Each MInst prints as
/// one instruction, except the two trap checks.
namespace forge::x86 {

/// 0-15 are the general registers, 16-31 the XMM registers, then virtual ones.
using MReg = std::uint32_t;

enum PhysReg : MReg {
    RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15,
    XMM0,  // XMM1..XMM15 follow.
};

inline constexpr MReg kPhysRegs = 32;
[[nodiscard]] inline bool is_virtual(MReg r) { return r >= kPhysRegs; }

enum class RegClass { Gpr, Xmm };

enum class Cond { E, NE, L, LE, G, GE, A, AE, B, BE, P, NP };

enum class MOp {
    Mov,  MovSD,                       // register or immediate to register
    Load, LoadSD,  Store,  StoreSD,    // through a pointer register
    Lea,                               // address of a frame slot
    LoadConst,                         // f64 constant from .rodata
    LoadParam,                         // incoming stack argument
    StoreArg, StoreArgSD,              // outgoing stack argument
    Reload, ReloadSD, Spill, SpillSD,  // inserted by the register allocator
    Add, Sub, IMul, And, Or, Xor, Shl, Sar, Neg,
    Cqo, IDiv,
    DivCheck,     // traps on division by zero or INT64_MIN / -1
    BoundsCheck,  // traps unless 0 <= reg < imm
    Cmp, Test, UComiSD, SetCC,
    AddSD, SubSD, MulSD, DivSD, XorPD, CvtSI2SD, CvtTSD2SI,
    Jmp, Jcc, Call, Ret, Ud2,
};

struct MOperand {
    enum class Kind { Reg, Imm };
    Kind kind = Kind::Imm;
    MReg reg = 0;
    std::int64_t imm = 0;
    bool use = false;  ///< The register is read.
    bool def = false;  ///< The register is written.

    [[nodiscard]] bool is_reg() const { return kind == Kind::Reg; }
    [[nodiscard]] static MOperand in(MReg r) { return {Kind::Reg, r, 0, true, false}; }
    [[nodiscard]] static MOperand out(MReg r) { return {Kind::Reg, r, 0, false, true}; }
    [[nodiscard]] static MOperand inout(MReg r) { return {Kind::Reg, r, 0, true, true}; }
    [[nodiscard]] static MOperand immediate(std::int64_t v) { return {Kind::Imm, 0, v, false, false}; }
};

struct MInst {
    MOp op = MOp::Ud2;
    std::vector<MOperand> ops;  ///< Destination first.
    Cond cond = Cond::E;
    std::uint32_t target = 0;  ///< Block index for jumps.
    std::string symbol;        ///< Call target.
    std::vector<MReg> implicit_uses;
    std::vector<MReg> implicit_defs;

    [[nodiscard]] bool is_move() const {
        return (op == MOp::Mov || op == MOp::MovSD) && ops.size() == 2 && ops[1].is_reg();
    }
};

struct MBlock {
    std::vector<MInst> instrs;
    std::vector<std::uint32_t> successors;
    int loop_depth = 0;
};

struct MFunction {
    std::string name;
    std::vector<MBlock> blocks;
    std::vector<RegClass> classes;  ///< Of virtual register kPhysRegs + i.
    std::int64_t alloca_slots = 0;
    std::int64_t spill_slots = 0;
    std::int64_t outgoing_slots = 0;
    std::vector<MReg> saved_registers;  ///< Callee-saved registers to preserve.

    [[nodiscard]] MReg new_vreg(RegClass c) {
        classes.push_back(c);
        return kPhysRegs + static_cast<MReg>(classes.size() - 1);
    }
    [[nodiscard]] MReg vreg_end() const { return kPhysRegs + static_cast<MReg>(classes.size()); }
    [[nodiscard]] RegClass class_of(MReg r) const {
        if (is_virtual(r)) return classes[r - kPhysRegs];
        return r >= XMM0 ? RegClass::Xmm : RegClass::Gpr;
    }
};

struct MModule {
    std::vector<MFunction> functions;
    std::vector<std::uint64_t> constants;  ///< Bit patterns of f64 literals.
};

[[nodiscard]] const char* reg_name(MReg r);

}  // namespace forge::x86
