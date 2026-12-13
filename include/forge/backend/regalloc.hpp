#pragma once

#include <optional>
#include <vector>

#include "forge/backend/machine.hpp"

namespace forge::x86 {

enum class Allocator { LinearScan, GraphColoring };

/// Registers the allocators may hand out, in order of preference. r10, r11,
/// xmm14 and xmm15 are reserved for moving spilled values; rsp and rbp hold the
/// frame.
[[nodiscard]] const std::vector<MReg>& allocatable(RegClass c);

/// Where a virtual register lives: a physical register or a spill slot.
struct Location {
    std::optional<MReg> reg;
    std::int64_t slot = -1;
};

/// Indexed by virtual register number minus kPhysRegs.
using Assignment = std::vector<Location>;

struct AllocationStats {
    int virtual_registers = 0;
    int spilled = 0;      ///< Virtual registers assigned to the stack.
    int reloads = 0;      ///< Load instructions added for spilled values.
    int spill_stores = 0; ///< Store instructions added for spilled values.
};

[[nodiscard]] Assignment linear_scan(const MFunction& fn);
[[nodiscard]] Assignment graph_coloring(const MFunction& fn);

/// Replaces virtual registers by their locations, adds spill code and records
/// the callee-saved registers the function now uses.
AllocationStats rewrite(MFunction& fn, const Assignment& assignment);

AllocationStats allocate_registers(MFunction& fn, Allocator allocator);

}  // namespace forge::x86
