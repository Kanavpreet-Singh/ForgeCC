#include <algorithm>
#include <unordered_set>

#include "forge/ir/analysis.hpp"
#include "forge/optimizer/passes.hpp"

namespace forge::opt {

bool dead_code_elimination(ir::Function& fn) {
    using namespace ir;
    std::unordered_map<Reg, const Instr*> definitions;
    for (const Block& block : fn.blocks) {
        for (const Instr& in : block.instrs) {
            if (in.dest != 0) definitions[in.dest] = &in;
        }
    }

    // Mark from the side effects; anything unmarked, including phi cycles, is dead.
    std::unordered_set<const Instr*> live;
    std::vector<const Instr*> worklist;
    for (const Block& block : fn.blocks) {
        for (const Instr& in : block.instrs) {
            if (in.has_side_effects() && live.insert(&in).second) worklist.push_back(&in);
        }
    }
    while (!worklist.empty()) {
        const Instr* in = worklist.back();
        worklist.pop_back();
        for (const Value& arg : in->args) {
            if (!arg.is_reg()) continue;
            const auto found = definitions.find(arg.reg);
            if (found != definitions.end() && live.insert(found->second).second) worklist.push_back(found->second);
        }
    }

    bool changed = false;
    for (Block& block : fn.blocks) {
        std::vector<Instr> kept;
        kept.reserve(live.size());
        // `live` holds addresses into block.instrs, so decide before moving.
        std::vector<bool> keep;
        keep.reserve(block.instrs.size());
        for (const Instr& in : block.instrs) keep.push_back(live.count(&in) != 0);
        for (std::size_t i = 0; i < block.instrs.size(); ++i) {
            if (keep[i]) kept.push_back(std::move(block.instrs[i]));
        }
        changed = changed || kept.size() != block.instrs.size();
        block.instrs = std::move(kept);
    }
    return changed;
}

bool unreachable_block_elimination(ir::Function& fn) { return ir::remove_unreachable_blocks(fn); }

}  // namespace forge::opt
