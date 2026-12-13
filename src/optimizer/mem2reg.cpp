#include <algorithm>
#include <unordered_set>

#include "forge/ir/analysis.hpp"
#include "forge/optimizer/passes.hpp"

namespace forge::opt {
namespace {

using namespace ir;

struct Variable {
    Reg slot = 0;
    Type type = Type::I64;
    std::vector<BlockId> stores;  ///< Blocks that assign the variable.
};

/// A one-slot alloca used only as the address of loads and stores.
std::vector<Variable> promotable(const Function& fn) {
    std::unordered_map<Reg, Variable> candidates;
    for (const Instr& in : fn.blocks[0].instrs) {
        if (in.op == Opcode::Alloca && in.imm == 1) candidates[in.dest].slot = in.dest;
    }
    for (BlockId b = 0; b < fn.blocks.size(); ++b) {
        for (const Instr& in : fn.blocks[b].instrs) {
            for (std::size_t i = 0; i < in.args.size(); ++i) {
                if (!in.args[i].is_reg()) continue;
                const auto found = candidates.find(in.args[i].reg);
                if (found == candidates.end()) continue;
                if (in.op == Opcode::Load) {
                    found->second.type = in.type;
                } else if (in.op == Opcode::Store && i == 0) {
                    found->second.stores.push_back(b);
                    found->second.type = in.args[1].type;
                } else {
                    candidates.erase(found);  // The address escapes.
                }
            }
        }
    }
    std::vector<Variable> result;
    for (auto& entry : candidates) result.push_back(std::move(entry.second));
    // Deterministic output regardless of hash order.
    std::sort(result.begin(), result.end(), [](const Variable& a, const Variable& b) { return a.slot < b.slot; });
    return result;
}

Value zero_of(Type type) {
    if (type == Type::F64) return Value::float_const(0.0);
    if (type == Type::Bool) return Value::bool_const(false);
    return Value::int_const(0);
}

}  // namespace

bool mem2reg(ir::Function& fn) {
    const std::vector<Variable> variables = promotable(fn);
    if (variables.empty()) return false;

    const DominatorTree dominators(fn);
    const auto frontiers = dominators.frontiers(fn);
    std::unordered_map<Reg, std::size_t> variable_of_slot;
    std::unordered_map<Reg, std::size_t> variable_of_phi;

    // Phi placement: the iterated dominance frontier of the storing blocks.
    for (std::size_t v = 0; v < variables.size(); ++v) {
        variable_of_slot[variables[v].slot] = v;
        std::vector<BlockId> worklist = variables[v].stores;
        std::unordered_set<BlockId> placed;
        while (!worklist.empty()) {
            const BlockId block = worklist.back();
            worklist.pop_back();
            for (const BlockId join : frontiers[block]) {
                if (!placed.insert(join).second) continue;
                Instr phi;
                phi.op = Opcode::Phi;
                phi.type = variables[v].type;
                phi.dest = fn.new_reg();
                variable_of_phi[phi.dest] = v;
                auto& instrs = fn.blocks[join].instrs;
                instrs.insert(instrs.begin(), std::move(phi));
                worklist.push_back(join);
            }
        }
    }

    // Renaming: walk the dominator tree keeping each variable's current value.
    std::vector<std::vector<Value>> current(variables.size());
    Replacements replacements;
    const auto top = [&](std::size_t v) {
        return current[v].empty() ? zero_of(variables[v].type) : current[v].back();
    };

    struct Frame {
        BlockId block;
        std::size_t next_child = 0;
        std::vector<std::size_t> pushed;  ///< Variables to pop on the way out.
    };
    std::vector<Frame> stack;

    const auto enter = [&](BlockId block) {
        Frame frame{block, 0, {}};
        std::vector<Instr> kept;
        for (Instr& in : fn.blocks[block].instrs) {
            if (in.op == Opcode::Phi) {
                if (const auto phi = variable_of_phi.find(in.dest); phi != variable_of_phi.end()) {
                    current[phi->second].push_back(in.result());
                    frame.pushed.push_back(phi->second);
                }
            } else if (in.op == Opcode::Alloca && variable_of_slot.count(in.dest) != 0) {
                continue;
            } else if ((in.op == Opcode::Load || in.op == Opcode::Store) && in.args[0].is_reg()) {
                if (const auto slot = variable_of_slot.find(in.args[0].reg); slot != variable_of_slot.end()) {
                    const std::size_t v = slot->second;
                    if (in.op == Opcode::Load) {
                        replacements[in.dest] = top(v);
                    } else {
                        current[v].push_back(resolve(in.args[1], replacements));
                        frame.pushed.push_back(v);
                    }
                    continue;
                }
            }
            kept.push_back(std::move(in));
        }
        fn.blocks[block].instrs = std::move(kept);

        for (const BlockId next : successors(fn.blocks[block])) {
            for (Instr& in : fn.blocks[next].instrs) {
                if (in.op != Opcode::Phi) break;
                const auto phi = variable_of_phi.find(in.dest);
                if (phi == variable_of_phi.end()) continue;
                in.args.push_back(top(phi->second));
                in.blocks.push_back(block);
            }
        }
        stack.push_back(std::move(frame));
    };

    enter(0);
    while (!stack.empty()) {
        Frame& frame = stack.back();
        const auto& children = dominators.children(frame.block);
        if (frame.next_child < children.size()) {
            const BlockId child = children[frame.next_child++];
            enter(child);  // Invalidates `frame`.
        } else {
            for (const std::size_t v : frame.pushed) current[v].pop_back();
            stack.pop_back();
        }
    }

    replace_uses(fn, replacements);
    return true;
}

}  // namespace forge::opt
