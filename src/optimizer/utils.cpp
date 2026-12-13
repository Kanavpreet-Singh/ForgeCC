#include "forge/optimizer/passes.hpp"

namespace forge::opt {

ir::Value resolve(ir::Value value, const Replacements& replacements) {
    while (value.is_reg()) {
        const auto found = replacements.find(value.reg);
        if (found == replacements.end()) break;
        value = found->second;
    }
    return value;
}

void replace_uses(ir::Function& fn, const Replacements& replacements) {
    if (replacements.empty()) return;
    for (ir::Block& block : fn.blocks) {
        for (ir::Instr& in : block.instrs) {
            for (ir::Value& arg : in.args) arg = resolve(arg, replacements);
        }
    }
}

}  // namespace forge::opt
