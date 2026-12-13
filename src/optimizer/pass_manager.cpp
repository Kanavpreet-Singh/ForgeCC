#include "forge/optimizer/pass_manager.hpp"

#include "forge/optimizer/passes.hpp"

namespace forge::opt {
namespace {

/// Bound on the fixed-point loop; real programs converge in a few rounds.
constexpr int kMaxRounds = 8;

}  // namespace

PassManager PassManager::for_level(Level level) {
    PassManager manager;
    if (level == Level::O0) return manager;

    manager.add({"mem2reg", mem2reg});
    if (level == Level::O1) {
        manager.add({"constant-folding", constant_folding});
        manager.add({"dead-code-elimination", dead_code_elimination});
        manager.add({"simplify-cfg", simplify_cfg});
        return manager;
    }
    manager.add_iterated({"constant-propagation", constant_propagation});
    manager.add_iterated({"constant-folding", constant_folding});
    manager.add_iterated({"algebraic-simplification", algebraic_simplification});
    manager.add_iterated({"common-subexpression-elimination", common_subexpression_elimination});
    manager.add_iterated({"dead-code-elimination", dead_code_elimination});
    manager.add_iterated({"unreachable-block-elimination", unreachable_block_elimination});
    manager.add_iterated({"simplify-cfg", simplify_cfg});
    return manager;
}

bool PassManager::apply(const Pass& pass, ir::Function& fn) const {
    const bool changed = pass.run(fn);
    if (changed && observer_) observer_(pass.name, fn);
    return changed;
}

void PassManager::run(ir::Module& module) const {
    for (ir::Function& fn : module.functions) {
        for (const Pass& pass : setup_) apply(pass, fn);
        for (int round = 0; round < kMaxRounds; ++round) {
            bool changed = false;
            for (const Pass& pass : iterated_) changed = apply(pass, fn) || changed;
            if (!changed) break;
        }
    }
}

}  // namespace forge::opt
