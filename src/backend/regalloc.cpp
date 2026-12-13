#include "forge/backend/regalloc.hpp"

#include <algorithm>
#include <cassert>
#include <set>

namespace forge::x86 {
namespace {

bool callee_saved(MReg r) { return r == RBX || (r >= R12 && r <= R15); }

}  // namespace

const std::vector<MReg>& allocatable(RegClass c) {
    // Caller-saved first: using them costs no save and restore.
    static const std::vector<MReg> general{RAX, RSI, RDI, R8, R9, RCX, RDX, RBX, R12, R13, R14, R15};
    static const std::vector<MReg> vector = [] {
        std::vector<MReg> regs;
        for (MReg i = 0; i < 14; ++i) regs.push_back(XMM0 + i);
        return regs;
    }();
    return c == RegClass::Gpr ? general : vector;
}

AllocationStats rewrite(MFunction& fn, const Assignment& assignment) {
    AllocationStats stats;
    stats.virtual_registers = static_cast<int>(fn.classes.size());
    std::set<MReg> saved;

    for (const Location& location : assignment) {
        if (location.slot >= 0) {
            ++stats.spilled;
            fn.spill_slots = std::max(fn.spill_slots, location.slot + 1);
        }
    }

    for (MBlock& block : fn.blocks) {
        std::vector<MInst> output;
        output.reserve(block.instrs.size());
        for (MInst& in : block.instrs) {
            struct Scratch {
                MReg vreg;
                MReg physical;
                bool use = false;
                bool def = false;
            };
            std::vector<Scratch> scratches;
            int general = 0;
            int vector = 0;
            for (MOperand& op : in.ops) {
                if (!op.is_reg() || !is_virtual(op.reg)) continue;
                const Location& location = assignment[op.reg - kPhysRegs];
                if (location.reg) {
                    op.reg = *location.reg;
                    continue;
                }
                assert(location.slot >= 0);
                auto found = std::find_if(scratches.begin(), scratches.end(),
                                          [&](const Scratch& s) { return s.vreg == op.reg; });
                if (found == scratches.end()) {
                    const bool is_vector = fn.class_of(op.reg) == RegClass::Xmm;
                    const MReg physical = is_vector ? XMM0 + 14 + static_cast<MReg>(vector++)
                                                    : (general++ == 0 ? R10 : R11);
                    assert(general <= 2 && vector <= 2);
                    scratches.push_back({op.reg, physical});
                    found = scratches.end() - 1;
                }
                found->use = found->use || op.use;
                found->def = found->def || op.def;
                op.reg = found->physical;
            }

            const auto transfer = [&](const Scratch& s, bool load) {
                const bool is_vector = s.physical >= XMM0;
                MInst move;
                move.op = load ? (is_vector ? MOp::ReloadSD : MOp::Reload) : (is_vector ? MOp::SpillSD : MOp::Spill);
                const auto slot = MOperand::immediate(assignment[s.vreg - kPhysRegs].slot);
                if (load) {
                    move.ops = {MOperand::out(s.physical), slot};
                    ++stats.reloads;
                } else {
                    move.ops = {slot, MOperand::in(s.physical)};
                    ++stats.spill_stores;
                }
                output.push_back(std::move(move));
            };
            for (const Scratch& s : scratches) {
                if (s.use) transfer(s, true);
            }
            const bool redundant = in.is_move() && in.ops[0].reg == in.ops[1].reg;
            for (const MOperand& op : in.ops) {
                if (op.is_reg() && callee_saved(op.reg) && !redundant) saved.insert(op.reg);
            }
            if (!redundant) output.push_back(std::move(in));
            for (const Scratch& s : scratches) {
                if (s.def) transfer(s, false);
            }
        }
        block.instrs = std::move(output);
    }
    fn.saved_registers.assign(saved.begin(), saved.end());
    return stats;
}

AllocationStats allocate_registers(MFunction& fn, Allocator allocator) {
    return rewrite(fn, allocator == Allocator::LinearScan ? linear_scan(fn) : graph_coloring(fn));
}

}  // namespace forge::x86
