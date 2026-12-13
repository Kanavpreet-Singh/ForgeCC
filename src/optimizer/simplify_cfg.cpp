#include <algorithm>

#include "forge/ir/analysis.hpp"
#include "forge/optimizer/passes.hpp"

namespace forge::opt {
namespace {

using namespace ir;

bool fold_branches(Function& fn) {
    bool changed = false;
    for (BlockId b = 0; b < fn.blocks.size(); ++b) {
        Instr& last = fn.blocks[b].terminator();
        if (last.op != Opcode::CondBr) continue;
        BlockId target = 0;
        if (last.blocks[0] == last.blocks[1]) {
            target = last.blocks[0];
        } else if (last.args[0].is_int()) {
            const bool taken = last.args[0].i != 0;
            target = last.blocks[taken ? 0 : 1];
            remove_phi_inputs(fn.blocks[last.blocks[taken ? 1 : 0]], b);
        } else {
            continue;
        }
        last.op = Opcode::Br;
        last.args.clear();
        last.blocks = {target};
        changed = true;
    }
    return changed;
}

/// Replaces phis whose inputs are all the same value (ignoring the phi itself).
bool remove_trivial_phis(Function& fn) {
    bool changed = false;
    bool progress = true;
    while (progress) {
        progress = false;
        Replacements replacements;
        for (Block& block : fn.blocks) {
            for (std::size_t i = 0; i < block.instrs.size();) {
                Instr& phi = block.instrs[i];
                if (phi.op != Opcode::Phi) break;
                Value only;
                bool trivial = true;
                for (const Value& raw : phi.args) {
                    const Value arg = resolve(raw, replacements);
                    if (arg.is_reg() && arg.reg == phi.dest) continue;
                    if (only.kind == Value::Kind::None) {
                        only = arg;
                    } else if (!only.same(arg)) {
                        trivial = false;
                        break;
                    }
                }
                if (!trivial || only.kind == Value::Kind::None) {
                    ++i;
                    continue;
                }
                replacements[phi.dest] = only;
                block.instrs.erase(block.instrs.begin() + static_cast<std::ptrdiff_t>(i));
                changed = progress = true;
            }
        }
        replace_uses(fn, replacements);
    }
    return changed;
}

/// Appends a block to its only predecessor when that predecessor only jumps to it.
bool merge_chains(Function& fn) {
    auto preds = predecessors(fn);
    bool changed = false;
    for (BlockId b = 0; b < fn.blocks.size(); ++b) {
        while (!fn.blocks[b].instrs.empty() && fn.blocks[b].terminator().op == Opcode::Br) {
            const BlockId next = fn.blocks[b].terminator().blocks[0];
            if (next == b || next == 0 || preds[next].size() != 1) break;
            if (!fn.blocks[next].instrs.empty() && fn.blocks[next].instrs.front().op == Opcode::Phi) break;

            auto& into = fn.blocks[b].instrs;
            auto& from = fn.blocks[next].instrs;
            into.pop_back();
            std::move(from.begin(), from.end(), std::back_inserter(into));
            from.clear();
            for (const BlockId after : successors(fn.blocks[b])) {
                std::replace(preds[after].begin(), preds[after].end(), next, b);
                for (Instr& in : fn.blocks[after].instrs) {
                    if (in.op != Opcode::Phi) break;
                    std::replace(in.blocks.begin(), in.blocks.end(), next, b);
                }
            }
            preds[next].clear();
            changed = true;
        }
    }
    if (!changed) return false;
    // Emptied blocks are unreachable now; give them a terminator until removal.
    for (Block& block : fn.blocks) {
        if (!block.instrs.empty()) continue;
        Instr in;
        in.op = Opcode::Unreachable;
        block.instrs.push_back(std::move(in));
    }
    remove_unreachable_blocks(fn);
    return true;
}

/// Redirects jumps that go through a block containing nothing but a jump.
bool skip_empty_blocks(Function& fn) {
    bool changed = false;
    auto preds = predecessors(fn);
    for (BlockId empty = 1; empty < fn.blocks.size(); ++empty) {
        if (fn.blocks[empty].instrs.size() != 1 || fn.blocks[empty].terminator().op != Opcode::Br) continue;
        const BlockId target = fn.blocks[empty].terminator().blocks[0];
        if (target == empty || preds[empty].empty()) continue;

        const bool has_phi = fn.blocks[target].instrs.front().op == Opcode::Phi;
        // A predecessor reaching `target` both ways would need two phi inputs.
        const bool conflict = has_phi && std::any_of(preds[empty].begin(), preds[empty].end(), [&](BlockId p) {
                                  return std::find(preds[target].begin(), preds[target].end(), p) !=
                                         preds[target].end();
                              });
        if (conflict) continue;

        for (const BlockId pred : preds[empty]) {
            auto& targets = fn.blocks[pred].terminator().blocks;
            std::replace(targets.begin(), targets.end(), empty, target);
        }
        for (Instr& phi : fn.blocks[target].instrs) {
            if (phi.op != Opcode::Phi) break;
            const auto at = std::find(phi.blocks.begin(), phi.blocks.end(), empty);
            if (at == phi.blocks.end()) continue;
            const auto index = static_cast<std::size_t>(at - phi.blocks.begin());
            const Value value = phi.args[index];
            phi.blocks[index] = preds[empty][0];
            for (std::size_t i = 1; i < preds[empty].size(); ++i) {
                phi.blocks.push_back(preds[empty][i]);
                phi.args.push_back(value);
            }
        }
        preds = predecessors(fn);
        changed = true;
    }
    if (changed) remove_unreachable_blocks(fn);
    return changed;
}

}  // namespace

bool simplify_cfg(ir::Function& fn) {
    bool changed = false;
    bool progress = true;
    while (progress) {
        progress = fold_branches(fn);
        progress = remove_unreachable_blocks(fn) || progress;
        progress = remove_trivial_phis(fn) || progress;
        progress = merge_chains(fn) || progress;
        progress = skip_empty_blocks(fn) || progress;
        changed = changed || progress;
    }
    return changed;
}

}  // namespace forge::opt
