#include "forge/ir/analysis.hpp"

#include <algorithm>

namespace forge::ir {

std::vector<BlockId> successors(const Block& block) {
    if (block.instrs.empty()) return {};
    const Instr& last = block.terminator();
    if (last.op == Opcode::Br) return {last.blocks[0]};
    if (last.op == Opcode::CondBr) {
        if (last.blocks[0] == last.blocks[1]) return {last.blocks[0]};
        return {last.blocks[0], last.blocks[1]};
    }
    return {};
}

std::vector<std::vector<BlockId>> predecessors(const Function& fn) {
    std::vector<std::vector<BlockId>> result(fn.blocks.size());
    for (BlockId b = 0; b < fn.blocks.size(); ++b) {
        for (const BlockId next : successors(fn.blocks[b])) result[next].push_back(b);
    }
    return result;
}

std::vector<BlockId> reverse_postorder(const Function& fn) {
    std::vector<BlockId> order;
    if (fn.blocks.empty()) return order;
    std::vector<bool> seen(fn.blocks.size(), false);
    // Explicit stack: long chains of blocks would overflow a recursive walk.
    struct Frame {
        BlockId block;
        std::vector<BlockId> next;
        std::size_t index = 0;
    };
    std::vector<Frame> stack;
    seen[0] = true;
    stack.push_back({0, successors(fn.blocks[0])});
    while (!stack.empty()) {
        Frame& top = stack.back();
        if (top.index < top.next.size()) {
            const BlockId child = top.next[top.index++];
            if (!seen[child]) {
                seen[child] = true;
                stack.push_back({child, successors(fn.blocks[child])});
            }
        } else {
            order.push_back(top.block);
            stack.pop_back();
        }
    }
    std::reverse(order.begin(), order.end());
    return order;
}

DominatorTree::DominatorTree(const Function& fn)
    : idom_(fn.blocks.size(), kNoBlock), children_(fn.blocks.size()) {
    const std::vector<BlockId> order = reverse_postorder(fn);
    if (order.empty()) return;
    std::vector<std::size_t> position(fn.blocks.size(), 0);
    for (std::size_t i = 0; i < order.size(); ++i) position[order[i]] = i;
    const auto preds = predecessors(fn);

    const auto intersect = [&](BlockId a, BlockId b) {
        while (a != b) {
            while (position[a] > position[b]) a = idom_[a];
            while (position[b] > position[a]) b = idom_[b];
        }
        return a;
    };

    idom_[order[0]] = order[0];
    bool changed = true;
    while (changed) {
        changed = false;
        for (std::size_t i = 1; i < order.size(); ++i) {
            const BlockId block = order[i];
            BlockId best = kNoBlock;
            for (const BlockId pred : preds[block]) {
                if (idom_[pred] == kNoBlock) continue;
                best = best == kNoBlock ? pred : intersect(pred, best);
            }
            if (idom_[block] != best) {
                idom_[block] = best;
                changed = true;
            }
        }
    }
    for (std::size_t i = 1; i < order.size(); ++i) children_[idom_[order[i]]].push_back(order[i]);
}

bool DominatorTree::dominates(BlockId a, BlockId b) const {
    if (idom_[b] == kNoBlock) return false;
    while (b != a) {
        if (idom_[b] == b) return false;
        b = idom_[b];
    }
    return true;
}

std::vector<std::vector<BlockId>> DominatorTree::frontiers(const Function& fn) const {
    std::vector<std::vector<BlockId>> result(fn.blocks.size());
    const auto preds = predecessors(fn);
    for (BlockId b = 0; b < fn.blocks.size(); ++b) {
        if (idom_[b] == kNoBlock || preds[b].size() < 2) continue;
        for (BlockId runner : preds[b]) {
            if (idom_[runner] == kNoBlock) continue;
            while (runner != idom_[b]) {
                if (result[runner].empty() || result[runner].back() != b) result[runner].push_back(b);
                runner = idom_[runner];
            }
        }
    }
    return result;
}

void remove_phi_inputs(Block& block, BlockId pred) {
    for (Instr& in : block.instrs) {
        if (in.op != Opcode::Phi) break;
        for (std::size_t i = in.blocks.size(); i-- > 0;) {
            if (in.blocks[i] != pred) continue;
            in.blocks.erase(in.blocks.begin() + static_cast<std::ptrdiff_t>(i));
            in.args.erase(in.args.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}

bool remove_unreachable_blocks(Function& fn) {
    const std::vector<BlockId> order = reverse_postorder(fn);
    if (order.size() == fn.blocks.size()) return false;

    std::vector<bool> reachable(fn.blocks.size(), false);
    for (const BlockId b : order) reachable[b] = true;

    for (BlockId dead = 0; dead < fn.blocks.size(); ++dead) {
        if (reachable[dead]) continue;
        for (const BlockId next : successors(fn.blocks[dead])) {
            if (reachable[next]) remove_phi_inputs(fn.blocks[next], dead);
        }
    }

    std::vector<BlockId> renumber(fn.blocks.size(), kNoBlock);
    std::vector<Block> kept;
    for (BlockId b = 0; b < fn.blocks.size(); ++b) {
        if (!reachable[b]) continue;
        renumber[b] = static_cast<BlockId>(kept.size());
        kept.push_back(std::move(fn.blocks[b]));
    }
    for (Block& block : kept) {
        for (Instr& in : block.instrs) {
            for (BlockId& target : in.blocks) target = renumber[target];
        }
    }
    fn.blocks = std::move(kept);
    return true;
}

}  // namespace forge::ir
