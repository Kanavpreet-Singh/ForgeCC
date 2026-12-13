#pragma once

#include <vector>

#include "forge/ir/ir.hpp"

namespace forge::ir {

inline constexpr BlockId kNoBlock = ~BlockId{0};

/// Successor blocks named by the terminator, without duplicates.
[[nodiscard]] std::vector<BlockId> successors(const Block& block);
[[nodiscard]] std::vector<std::vector<BlockId>> predecessors(const Function& fn);
/// Blocks reachable from the entry, each before its successors except on back edges.
[[nodiscard]] std::vector<BlockId> reverse_postorder(const Function& fn);

/// Dominator tree built with the Cooper-Harvey-Kennedy iterative algorithm.
class DominatorTree {
public:
    explicit DominatorTree(const Function& fn);

    /// Immediate dominator; the entry is its own. kNoBlock if unreachable.
    [[nodiscard]] BlockId idom(BlockId block) const { return idom_[block]; }
    [[nodiscard]] bool dominates(BlockId a, BlockId b) const;
    [[nodiscard]] const std::vector<BlockId>& children(BlockId block) const { return children_[block]; }
    /// Dominance frontier of every block.
    [[nodiscard]] std::vector<std::vector<BlockId>> frontiers(const Function& fn) const;

private:
    std::vector<BlockId> idom_;
    std::vector<std::vector<BlockId>> children_;
};

/// Deletes unreachable blocks, renumbers the rest and drops phi inputs that came
/// from deleted blocks. Returns true if anything was removed.
bool remove_unreachable_blocks(Function& fn);

/// Removes from `block`'s phis the inputs arriving from `pred`.
void remove_phi_inputs(Block& block, BlockId pred);

}  // namespace forge::ir
