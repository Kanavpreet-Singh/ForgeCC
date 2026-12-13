#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_set>

#include "forge/backend/liveness.hpp"
#include "forge/backend/regalloc.hpp"

namespace forge::x86 {
namespace {

struct Node {
    std::unordered_set<MReg> neighbors;  ///< Virtual registers only.
    std::uint32_t forbidden = 0;         ///< Bit mask of physical registers.
    std::vector<MReg> hints;             ///< Copy partners.
    double cost = 0;                     ///< Estimated dynamic accesses.
    bool used = false;
};

std::vector<Node> build_graph(const MFunction& fn) {
    const Liveness liveness = compute_liveness(fn);
    std::vector<Node> nodes(fn.vreg_end());

    const auto interfere = [&](MReg a, MReg b) {
        if (a == b) return;
        if (!is_virtual(a) && !is_virtual(b)) return;
        if (!is_virtual(a)) {
            nodes[b].forbidden |= 1u << a;
        } else if (!is_virtual(b)) {
            nodes[a].forbidden |= 1u << b;
        } else if (fn.class_of(a) == fn.class_of(b)) {
            nodes[a].neighbors.insert(b);
            nodes[b].neighbors.insert(a);
        }
    };

    for (std::size_t b = 0; b < fn.blocks.size(); ++b) {
        const double weight = std::pow(10.0, std::min(fn.blocks[b].loop_depth, 6));
        RegSet live = liveness.live_out[b];
        const auto& instrs = fn.blocks[b].instrs;
        for (std::size_t i = instrs.size(); i-- > 0;) {
            const MInst& in = instrs[i];
            std::vector<MReg> defs;
            for_each_def(in, [&](MReg r) { defs.push_back(r); });
            if (in.is_move()) {
                // The source and destination of a copy hold the same value.
                live.erase(in.ops[1].reg);
                nodes[in.ops[0].reg].hints.push_back(in.ops[1].reg);
                nodes[in.ops[1].reg].hints.push_back(in.ops[0].reg);
            }
            for (const MReg d : defs) {
                live.for_each([&](MReg l) { interfere(d, l); });
                for (const MReg other : defs) interfere(d, other);
                nodes[d].used = true;
                nodes[d].cost += weight;
            }
            for (const MReg d : defs) live.erase(d);
            for_each_use(in, [&](MReg r) {
                live.insert(r);
                nodes[r].used = true;
                nodes[r].cost += weight;
            });
        }
    }
    return nodes;
}

std::uint32_t pool_mask(RegClass c) {
    std::uint32_t mask = 0;
    for (const MReg r : allocatable(c)) mask |= 1u << r;
    return mask;
}

}  // namespace

/// Chaitin-Briggs colouring with optimistic spilling. Copies are not coalesced
/// in the graph; instead colouring prefers a copy partner's colour. Spilled
/// values use the reserved scratch registers, so no second round is needed.
Assignment graph_coloring(const MFunction& fn) {
    std::vector<Node> nodes = build_graph(fn);
    Assignment assignment(fn.classes.size());

    std::vector<std::size_t> degree(fn.vreg_end(), 0);
    std::vector<bool> removed(fn.vreg_end(), false);
    std::vector<MReg> pending;
    for (MReg r = kPhysRegs; r < fn.vreg_end(); ++r) {
        if (!nodes[r].used) continue;
        pending.push_back(r);
        const std::uint32_t blocked = nodes[r].forbidden & pool_mask(fn.class_of(r));
        degree[r] = nodes[r].neighbors.size() + static_cast<std::size_t>(std::popcount(blocked));
    }

    // Simplify: remove nodes that are sure to get a colour; when none is left,
    // optimistically remove the cheapest one relative to its degree.
    std::vector<MReg> stack;
    stack.reserve(pending.size());
    std::vector<MReg> easy;
    const auto colors = [&](MReg r) { return allocatable(fn.class_of(r)).size(); };
    for (const MReg r : pending) {
        if (degree[r] < colors(r)) easy.push_back(r);
    }
    const auto remove = [&](MReg r) {
        removed[r] = true;
        stack.push_back(r);
        for (const MReg n : nodes[r].neighbors) {
            if (removed[n]) continue;
            if (degree[n]-- == colors(n)) easy.push_back(n);
        }
    };
    std::size_t total = pending.size();
    while (stack.size() < total) {
        if (!easy.empty()) {
            const MReg r = easy.back();
            easy.pop_back();
            if (!removed[r]) remove(r);
            continue;
        }
        MReg best = 0;
        double best_priority = 0;
        for (const MReg r : pending) {
            if (removed[r]) continue;
            const double priority = nodes[r].cost / static_cast<double>(degree[r] + 1);
            if (best == 0 || priority < best_priority) {
                best = r;
                best_priority = priority;
            }
        }
        remove(best);
    }

    // Select: colour in reverse removal order.
    std::int64_t next_slot = 0;
    while (!stack.empty()) {
        const MReg r = stack.back();
        stack.pop_back();
        std::uint32_t free = pool_mask(fn.class_of(r)) & ~nodes[r].forbidden;
        for (const MReg n : nodes[r].neighbors) {
            if (const auto reg = assignment[n - kPhysRegs].reg) free &= ~(1u << *reg);
        }
        Location& location = assignment[r - kPhysRegs];
        if (free == 0) {
            location.slot = next_slot++;
            continue;
        }
        for (const MReg hint : nodes[r].hints) {
            const std::optional<MReg> candidate =
                is_virtual(hint) ? assignment[hint - kPhysRegs].reg : std::optional<MReg>(hint);
            if (candidate && (free & (1u << *candidate)) != 0) {
                location.reg = candidate;
                break;
            }
        }
        if (!location.reg) {
            for (const MReg candidate : allocatable(fn.class_of(r))) {
                if ((free & (1u << candidate)) != 0) {
                    location.reg = candidate;
                    break;
                }
            }
        }
    }
    return assignment;
}

}  // namespace forge::x86
