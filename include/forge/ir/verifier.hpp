#pragma once

#include <string>
#include <vector>

#include "forge/ir/ir.hpp"

namespace forge::ir {

/// Checks the structural, SSA and typing invariants of a module. Returns one
/// message per violation; an empty result means the IR is well formed.
[[nodiscard]] std::vector<std::string> verify(const Module& module);

}  // namespace forge::ir
