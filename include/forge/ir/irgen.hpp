#pragma once

#include "forge/ast/ast.hpp"
#include "forge/ir/ir.hpp"

namespace forge::ir {

/// Lowers a program that passed semantic analysis. Scalars live in stack slots;
/// run `mem2reg` afterwards to obtain SSA form with phi nodes.
[[nodiscard]] Module lower(const ast::Program& program);

}  // namespace forge::ir
