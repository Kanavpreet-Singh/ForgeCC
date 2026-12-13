#pragma once

#include <optional>
#include <unordered_map>

#include "forge/ir/ir.hpp"

/// Each pass transforms one function and returns true if it changed anything.
namespace forge::opt {

/// Promotes scalar stack slots to SSA values, inserting phi nodes at dominance
/// frontiers (Cytron et al.). Requires that there are no unreachable blocks.
bool mem2reg(ir::Function& fn);

/// Evaluates instructions whose operands are all constants.
bool constant_folding(ir::Function& fn);

/// Sparse conditional constant propagation: propagates constants through phis
/// while ignoring edges that can never be taken. Requires SSA form.
bool constant_propagation(ir::Function& fn);

/// Removes instructions whose results never reach a side effect.
bool dead_code_elimination(ir::Function& fn);

/// Removes computations already performed in a dominating block.
bool common_subexpression_elimination(ir::Function& fn);

/// Rewrites identities such as `x + 0` and multiplications by powers of two.
bool algebraic_simplification(ir::Function& fn);

/// Deletes blocks that cannot be reached from the entry.
bool unreachable_block_elimination(ir::Function& fn);

/// Folds constant branches, removes trivial phis and empty blocks, and merges
/// straight-line block chains.
bool simplify_cfg(ir::Function& fn);

// ---- shared helpers ------------------------------------------------------

using Replacements = std::unordered_map<ir::Reg, ir::Value>;

/// Substitutes every use of a mapped register, following chains of mappings.
void replace_uses(ir::Function& fn, const Replacements& replacements);
[[nodiscard]] ir::Value resolve(ir::Value value, const Replacements& replacements);

/// Result of an instruction with constant operands. Empty when it cannot be
/// evaluated at compile time, including operations that would trap.
[[nodiscard]] std::optional<ir::Value> evaluate(const ir::Instr& instr);

}  // namespace forge::opt
