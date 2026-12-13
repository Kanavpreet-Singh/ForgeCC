#include <algorithm>

#include "forge/backend/liveness.hpp"
#include "forge/backend/regalloc.hpp"

namespace forge::x86 {
namespace {

struct Interval {
    MReg reg;
    std::uint32_t start;
    std::uint32_t end;
};

/// For each virtual register, the registers it is copied to or from. Sharing one
/// location with them turns the copy into a no-op.
std::vector<std::vector<MReg>> move_hints(const MFunction& fn) {
    std::vector<std::vector<MReg>> hints(fn.vreg_end());
    for (const MBlock& block : fn.blocks) {
        for (const MInst& in : block.instrs) {
            if (!in.is_move()) continue;
            hints[in.ops[0].reg].push_back(in.ops[1].reg);
            hints[in.ops[1].reg].push_back(in.ops[0].reg);
        }
    }
    return hints;
}

}  // namespace

/// Poletto and Sarkar's linear scan. Intervals are the hull of each live range;
/// physical registers claimed by instructions are tracked precisely.
Assignment linear_scan(const MFunction& fn) {
    const LiveRanges ranges = compute_live_ranges(fn);
    const auto hints = move_hints(fn);
    Assignment assignment(fn.classes.size());

    std::vector<Interval> intervals;
    for (MReg r = kPhysRegs; r < fn.vreg_end(); ++r) {
        const auto& segments = ranges.segments[r];
        if (!segments.empty()) intervals.push_back({r, segments.front().begin, segments.back().end});
    }
    std::sort(intervals.begin(), intervals.end(), [](const Interval& a, const Interval& b) {
        return a.start != b.start ? a.start < b.start : a.reg < b.reg;
    });

    std::int64_t next_slot = 0;
    std::vector<Interval> active;
    for (const Interval& current : intervals) {
        active.erase(std::remove_if(active.begin(), active.end(),
                                    [&](const Interval& i) { return i.end < current.start; }),
                     active.end());

        const auto& mine = ranges.segments[current.reg];
        const auto compatible = [&](MReg physical) { return !overlaps(mine, ranges.segments[physical]); };
        const auto taken = [&](MReg physical) {
            return std::any_of(active.begin(), active.end(), [&](const Interval& i) {
                return *assignment[i.reg - kPhysRegs].reg == physical;
            });
        };
        const RegClass c = fn.class_of(current.reg);
        const std::vector<MReg>& pool = allocatable(c);
        const auto usable = [&](MReg physical) {
            return std::find(pool.begin(), pool.end(), physical) != pool.end() && compatible(physical) &&
                   !taken(physical);
        };

        std::optional<MReg> chosen;
        for (const MReg hint : hints[current.reg]) {
            std::optional<MReg> candidate;
            if (!is_virtual(hint)) {
                candidate = hint;
            } else {
                candidate = assignment[hint - kPhysRegs].reg;
            }
            if (candidate && usable(*candidate)) {
                chosen = candidate;
                break;
            }
        }
        if (!chosen) {
            const auto found = std::find_if(pool.begin(), pool.end(), usable);
            if (found != pool.end()) chosen = *found;
        }

        if (!chosen) {
            // Spill whichever interval lives longest, if its register suits us.
            auto victim = active.end();
            for (auto it = active.begin(); it != active.end(); ++it) {
                if (fn.class_of(it->reg) != c || !compatible(*assignment[it->reg - kPhysRegs].reg)) continue;
                if (victim == active.end() || it->end > victim->end) victim = it;
            }
            if (victim == active.end() || victim->end <= current.end) {
                assignment[current.reg - kPhysRegs].slot = next_slot++;
                continue;
            }
            Location& evicted = assignment[victim->reg - kPhysRegs];
            chosen = evicted.reg;
            evicted.reg.reset();
            evicted.slot = next_slot++;
            active.erase(victim);
        }
        assignment[current.reg - kPhysRegs].reg = chosen;
        active.push_back(current);
    }
    return assignment;
}

}  // namespace forge::x86
