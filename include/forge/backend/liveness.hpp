#pragma once

#include <bit>
#include <cstdint>
#include <vector>

#include "forge/backend/machine.hpp"

namespace forge::x86 {

/// Fixed-size set of register numbers.
class RegSet {
public:
    explicit RegSet(std::size_t size = 0) : words_((size + 63) / 64, 0) {}

    void insert(MReg r) { words_[r / 64] |= bit(r); }
    void erase(MReg r) { words_[r / 64] &= ~bit(r); }
    [[nodiscard]] bool contains(MReg r) const { return (words_[r / 64] & bit(r)) != 0; }

    /// Adds `other` minus `except`. Returns true if this set grew.
    bool merge(const RegSet& other, const RegSet& except) {
        bool changed = false;
        for (std::size_t i = 0; i < words_.size(); ++i) {
            const std::uint64_t next = words_[i] | (other.words_[i] & ~except.words_[i]);
            changed = changed || next != words_[i];
            words_[i] = next;
        }
        return changed;
    }

    template <typename F>
    void for_each(F&& f) const {
        for (std::size_t i = 0; i < words_.size(); ++i) {
            for (std::uint64_t w = words_[i]; w != 0; w &= w - 1) {
                f(static_cast<MReg>(i * 64 + static_cast<std::size_t>(std::countr_zero(w))));
            }
        }
    }

private:
    static std::uint64_t bit(MReg r) { return std::uint64_t{1} << (r % 64); }
    std::vector<std::uint64_t> words_;
};

template <typename F>
void for_each_use(const MInst& in, F&& f) {
    for (const MOperand& op : in.ops) {
        if (op.is_reg() && op.use) f(op.reg);
    }
    for (const MReg r : in.implicit_uses) f(r);
}

template <typename F>
void for_each_def(const MInst& in, F&& f) {
    for (const MOperand& op : in.ops) {
        if (op.is_reg() && op.def) f(op.reg);
    }
    for (const MReg r : in.implicit_defs) f(r);
}

struct Liveness {
    std::vector<RegSet> live_in;
    std::vector<RegSet> live_out;
};

/// Backward data-flow over the machine CFG, for physical and virtual registers.
[[nodiscard]] Liveness compute_liveness(const MFunction& fn);

/// Closed range of positions. Instruction i reads at 2i and writes at 2i+1.
struct Segment {
    std::uint32_t begin;
    std::uint32_t end;
};

/// Sorted, disjoint segments for every register, indexed by register number.
struct LiveRanges {
    std::vector<std::vector<Segment>> segments;
};

[[nodiscard]] LiveRanges compute_live_ranges(const MFunction& fn);

/// True if two sorted segment lists share a position.
[[nodiscard]] bool overlaps(const std::vector<Segment>& a, const std::vector<Segment>& b);

}  // namespace forge::x86
