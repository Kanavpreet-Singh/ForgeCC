#pragma once

#include <string>

#include "forge/backend/regalloc.hpp"
#include "forge/ir/ir.hpp"

namespace forge::x86 {

struct CodegenStats {
    AllocationStats allocation;  ///< Summed over all functions.
    int instructions = 0;        ///< Assembly instructions emitted.
};

struct CodegenResult {
    std::string assembly;  ///< GNU assembler, AT&T syntax.
    CodegenStats stats;
};

/// Translates verified IR into assembly for Linux x86-64. Functions are named
/// `fg_<name>` so they cannot collide with libc.
[[nodiscard]] CodegenResult generate(const ir::Module& module, Allocator allocator);

/// Prints a module whose registers have all been allocated.
[[nodiscard]] std::string emit_assembly(const MModule& module, int& instruction_count);

}  // namespace forge::x86
