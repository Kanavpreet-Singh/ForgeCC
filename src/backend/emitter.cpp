#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>

#include "forge/backend/codegen.hpp"

namespace forge::x86 {
namespace {

const char* byte_name(MReg r) {
    static constexpr const char* names[] = {"%al",   "%cl",   "%dl",   "%bl",   "%spl",  "%bpl",
                                            "%sil",  "%dil",  "%r8b",  "%r9b",  "%r10b", "%r11b",
                                            "%r12b", "%r13b", "%r14b", "%r15b"};
    return names[r];
}

const char* dword_name(MReg r) {
    static constexpr const char* names[] = {"%eax",  "%ecx",  "%edx",  "%ebx",  "%esp",  "%ebp",
                                            "%esi",  "%edi",  "%r8d",  "%r9d",  "%r10d", "%r11d",
                                            "%r12d", "%r13d", "%r14d", "%r15d"};
    return names[r];
}

const char* suffix(Cond c) {
    static constexpr const char* names[] = {"e", "ne", "l", "le", "g", "ge", "a", "ae", "b", "be", "p", "np"};
    return names[static_cast<int>(c)];
}

class FunctionEmitter {
public:
    FunctionEmitter(const MFunction& fn, std::string& out, int& count) : fn_(fn), out_(out), count_(count) {}

    void run() {
        const std::string symbol = "fg_" + fn_.name;
        out_ += "\t.p2align 4\n\t.globl " + symbol + "\n\t.type " + symbol + ", @function\n" + symbol + ":\n";
        prologue();
        for (std::size_t b = 0; b < fn_.blocks.size(); ++b) {
            out_ += block_label(b) + ":\n";
            const auto& instrs = fn_.blocks[b].instrs;
            for (std::size_t i = 0; i < instrs.size(); ++i) {
                // A jump to the block printed next can fall through.
                if (instrs[i].op == MOp::Jmp && i + 1 == instrs.size() && instrs[i].target == b + 1) continue;
                instruction(instrs[i]);
            }
        }
        epilogue();
        traps();
        out_ += "\t.size " + symbol + ", .-" + symbol + "\n\n";
    }

private:
    void line(const std::string& text) {
        out_ += "\t" + text + "\n";
        ++count_;
    }
    [[nodiscard]] std::string local(const std::string& name) const { return ".L" + fn_.name + "." + name; }
    [[nodiscard]] std::string block_label(std::size_t b) const { return local("bb" + std::to_string(b)); }

    [[nodiscard]] std::int64_t saved_bytes() const {
        return 8 * static_cast<std::int64_t>(fn_.saved_registers.size());
    }

    /// Bytes reserved below the saved registers, keeping %rsp 16-byte aligned.
    [[nodiscard]] std::int64_t frame_bytes() const {
        std::int64_t slots = fn_.alloca_slots + fn_.spill_slots + fn_.outgoing_slots;
        if ((static_cast<std::int64_t>(fn_.saved_registers.size()) + slots) % 2 != 0) ++slots;
        return 8 * slots;
    }

    /// Address of frame slot `index`; slot 0 is just below the saved registers.
    [[nodiscard]] std::string slot(std::int64_t index) const {
        return std::to_string(-(saved_bytes() + 8 * (index + 1))) + "(%rbp)";
    }
    [[nodiscard]] std::string spill_slot(std::int64_t index) const { return slot(fn_.alloca_slots + index); }

    void prologue() {
        line("pushq %rbp");
        line("movq %rsp, %rbp");
        for (const MReg r : fn_.saved_registers) line(std::string("pushq ") + reg_name(r));
        if (const auto bytes = frame_bytes(); bytes > 0) line("subq $" + std::to_string(bytes) + ", %rsp");
    }

    void epilogue() {
        out_ += local("return") + ":\n";
        line("leaq " + std::to_string(-saved_bytes()) + "(%rbp), %rsp");
        for (auto r = fn_.saved_registers.rbegin(); r != fn_.saved_registers.rend(); ++r) {
            line(std::string("popq ") + reg_name(*r));
        }
        line("popq %rbp");
        line("ret");
    }

    void traps() {
        const auto trap = [&](bool used, const char* label, const char* handler) {
            if (!used) return;
            out_ += local(label) + ":\n";
            line(std::string("call ") + handler);
        };
        trap(divides_, "divzero", "forge_trap_divide_by_zero");
        trap(divides_, "overflow", "forge_trap_overflow");
        trap(checks_bounds_, "bounds", "forge_trap_bounds");
    }

    [[nodiscard]] std::string value(const MOperand& op) const {
        return op.is_reg() ? reg_name(op.reg) : "$" + std::to_string(op.imm);
    }

    void instruction(const MInst& in) {
        const auto first = [&] { return value(in.ops[0]); };
        const auto second = [&] { return value(in.ops[1]); };
        // AT&T order: source, destination.
        const auto binary = [&](const char* name) { line(std::string(name) + " " + second() + ", " + first()); };

        switch (in.op) {
            case MOp::Mov:
                if (!in.ops[1].is_reg()) return move_immediate(in.ops[0].reg, in.ops[1].imm);
                return binary("movq");
            case MOp::MovSD: return binary("movsd");
            case MOp::Load: return line("movq (" + second() + "), " + first());
            case MOp::LoadSD: return line("movsd (" + second() + "), " + first());
            case MOp::Store: return line("movq " + second() + ", (" + first() + ")");
            case MOp::StoreSD: return line("movsd " + second() + ", (" + first() + ")");
            case MOp::Lea: return line("leaq " + slot(in.ops[1].imm) + ", " + first());
            case MOp::LoadConst: return line("movsd .LC" + std::to_string(in.ops[1].imm) + "(%rip), " + first());
            case MOp::LoadParam:
                return line((in.ops[0].reg >= XMM0 ? "movsd " : "movq ") + std::to_string(16 + 8 * in.ops[1].imm) +
                            "(%rbp), " + first());
            case MOp::StoreArg: return line("movq " + second() + ", " + std::to_string(8 * in.ops[0].imm) + "(%rsp)");
            case MOp::StoreArgSD:
                return line("movsd " + second() + ", " + std::to_string(8 * in.ops[0].imm) + "(%rsp)");
            case MOp::Reload: return line("movq " + spill_slot(in.ops[1].imm) + ", " + first());
            case MOp::ReloadSD: return line("movsd " + spill_slot(in.ops[1].imm) + ", " + first());
            case MOp::Spill: return line("movq " + second() + ", " + spill_slot(in.ops[0].imm));
            case MOp::SpillSD: return line("movsd " + second() + ", " + spill_slot(in.ops[0].imm));
            case MOp::Add: return binary("addq");
            case MOp::Sub: return binary("subq");
            case MOp::IMul: return binary("imulq");
            case MOp::And: return binary("andq");
            case MOp::Or: return binary("orq");
            case MOp::Xor: return binary("xorq");
            case MOp::Shl:
            case MOp::Sar: {
                const std::string count = in.ops[1].is_reg() ? "%cl" : second();
                return line(std::string(in.op == MOp::Shl ? "shlq " : "sarq ") + count + ", " + first());
            }
            case MOp::Neg: return line("negq " + first());
            case MOp::Cqo: return line("cqto");
            case MOp::IDiv: return line("idivq " + first());
            case MOp::DivCheck: {
                divides_ = true;
                const std::string dividend = first();
                const std::string divisor = second();
                line("testq " + divisor + ", " + divisor);
                line("je " + local("divzero"));
                line("cmpq $-1, " + divisor);
                line("jne 1f");
                // Subtracting 1 overflows only for INT64_MIN.
                line("cmpq $1, " + dividend);
                line("jo " + local("overflow"));
                out_ += "1:\n";
                return;
            }
            case MOp::BoundsCheck:
                checks_bounds_ = true;
                line("cmpq " + second() + ", " + first());
                // Unsigned comparison also rejects negative indices.
                return line("jae " + local("bounds"));
            case MOp::Cmp: return binary("cmpq");
            case MOp::Test: return binary("testq");
            case MOp::UComiSD: return binary("ucomisd");
            case MOp::SetCC: {
                const MReg r = in.ops[0].reg;
                line(std::string("set") + suffix(in.cond) + " " + byte_name(r));
                return line(std::string("movzbl ") + byte_name(r) + ", " + dword_name(r));
            }
            case MOp::AddSD: return binary("addsd");
            case MOp::SubSD: return binary("subsd");
            case MOp::MulSD: return binary("mulsd");
            case MOp::DivSD: return binary("divsd");
            case MOp::XorPD: return binary("xorpd");
            case MOp::CvtSI2SD: return binary("cvtsi2sdq");
            case MOp::CvtTSD2SI: return binary("cvttsd2si");
            case MOp::Jmp: return line("jmp " + block_label(in.target));
            case MOp::Jcc: return line(std::string("j") + suffix(in.cond) + " " + block_label(in.target));
            case MOp::Call: return line("call " + in.symbol);
            case MOp::Ret: return line("jmp " + local("return"));
            case MOp::Ud2: return line("ud2");
        }
    }

    void move_immediate(MReg target, std::int64_t v) {
        // The flags must survive: a copy can sit between a comparison and its
        // jump, so `xor` is not used to zero a register.
        if (v >= 0 && v <= 0xffffffffLL) {
            line("movl $" + std::to_string(v) + ", " + dword_name(target));
        } else if (v >= INT32_MIN && v < 0) {
            line("movq $" + std::to_string(v) + ", " + reg_name(target));
        } else {
            line("movabsq $" + std::to_string(v) + ", " + reg_name(target));
        }
    }

    const MFunction& fn_;
    std::string& out_;
    int& count_;
    bool divides_ = false;
    bool checks_bounds_ = false;
};

}  // namespace

std::string emit_assembly(const MModule& module, int& instruction_count) {
    std::string out = "\t.text\n";
    for (const MFunction& fn : module.functions) FunctionEmitter(fn, out, instruction_count).run();
    if (!module.constants.empty()) {
        out += "\t.section .rodata\n\t.p2align 3\n";
        for (std::size_t i = 0; i < module.constants.size(); ++i) {
            char text[64];
            std::snprintf(text, sizeof text, ".LC%zu:\n\t.quad 0x%016llx\n", i,
                          static_cast<unsigned long long>(module.constants[i]));
            out += text;
        }
    }
    out += "\t.section .note.GNU-stack,\"\",@progbits\n";
    return out;
}

}  // namespace forge::x86
