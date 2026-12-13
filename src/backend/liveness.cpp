#include "forge/backend/liveness.hpp"

#include <algorithm>

namespace forge::x86 {

Liveness compute_liveness(const MFunction& fn) {
    const std::size_t registers = fn.vreg_end();
    const std::size_t blocks = fn.blocks.size();
    std::vector<RegSet> gen(blocks, RegSet(registers));
    std::vector<RegSet> kill(blocks, RegSet(registers));
    for (std::size_t b = 0; b < blocks; ++b) {
        for (const MInst& in : fn.blocks[b].instrs) {
            for_each_use(in, [&](MReg r) {
                if (!kill[b].contains(r)) gen[b].insert(r);
            });
            for_each_def(in, [&](MReg r) { kill[b].insert(r); });
        }
    }

    Liveness result{std::vector<RegSet>(blocks, RegSet(registers)), std::vector<RegSet>(blocks, RegSet(registers))};
    const RegSet none(registers);
    for (std::size_t b = 0; b < blocks; ++b) result.live_in[b].merge(gen[b], none);

    bool changed = true;
    while (changed) {
        changed = false;
        // Visiting blocks in reverse converges quickly for mostly forward CFGs.
        for (std::size_t b = blocks; b-- > 0;) {
            for (const std::uint32_t next : fn.blocks[b].successors) {
                changed = result.live_out[b].merge(result.live_in[next], none) || changed;
            }
            changed = result.live_in[b].merge(result.live_out[b], kill[b]) || changed;
        }
    }
    return result;
}

LiveRanges compute_live_ranges(const MFunction& fn) {
    const Liveness liveness = compute_liveness(fn);
    LiveRanges result;
    result.segments.resize(fn.vreg_end());
    std::vector<std::uint32_t> open_end(fn.vreg_end(), 0);

    std::uint32_t index = 0;
    for (std::size_t b = 0; b < fn.blocks.size(); ++b) {
        const auto& instrs = fn.blocks[b].instrs;
        const std::uint32_t first = index;
        index += static_cast<std::uint32_t>(instrs.size());
        if (instrs.empty()) continue;

        RegSet live(fn.vreg_end());
        liveness.live_out[b].for_each([&](MReg r) {
            live.insert(r);
            open_end[r] = 2 * index - 1;
        });
        for (std::size_t i = instrs.size(); i-- > 0;) {
            const std::uint32_t at = first + static_cast<std::uint32_t>(i);
            for_each_def(instrs[i], [&](MReg r) {
                // A dead definition still occupies the register when written.
                result.segments[r].push_back({2 * at + 1, live.contains(r) ? open_end[r] : 2 * at + 1});
                live.erase(r);
            });
            for_each_use(instrs[i], [&](MReg r) {
                if (live.contains(r)) return;
                live.insert(r);
                open_end[r] = 2 * at;
            });
        }
        live.for_each([&](MReg r) { result.segments[r].push_back({2 * first, open_end[r]}); });
    }

    for (auto& segments : result.segments) {
        std::sort(segments.begin(), segments.end(),
                  [](const Segment& a, const Segment& b) { return a.begin < b.begin; });
        std::size_t kept = 0;
        for (const Segment& s : segments) {
            if (kept > 0 && s.begin <= segments[kept - 1].end + 1) {
                segments[kept - 1].end = std::max(segments[kept - 1].end, s.end);
            } else {
                segments[kept++] = s;
            }
        }
        segments.resize(kept);
    }
    return result;
}

bool overlaps(const std::vector<Segment>& a, const std::vector<Segment>& b) {
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i].end < b[j].begin) {
            ++i;
        } else if (b[j].end < a[i].begin) {
            ++j;
        } else {
            return true;
        }
    }
    return false;
}

}  // namespace forge::x86
