#pragma once

#include "forge/backend/machine.hpp"
#include "forge/ir/ir.hpp"

namespace forge::x86 {

/// Selects instructions for a verified module, following the System V AMD64
/// calling convention. Phi nodes become copies on the incoming edges.
[[nodiscard]] MModule select_instructions(ir::Module module);

}  // namespace forge::x86
