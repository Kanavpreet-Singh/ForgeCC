#include <map>
#include <string>
#include <utility>

#include "forge/ir/analysis.hpp"
#include "forge/optimizer/passes.hpp"

namespace forge::opt {
namespace {

using namespace ir;

/// Pure operations: equal operands always give an equal result. A repeated
/// division or bounds check can also go, since the first one would have trapped.
bool eligible(Opcode op) {
    switch (op) {
        case Opcode::Alloca:
        case Opcode::Load:
        case Opcode::Store:
        case Opcode::Call:
        case Opcode::Print:
        case Opcode::Phi:
        case Opcode::Br:
        case Opcode::CondBr:
        case Opcode::Ret:
        case Opcode::Unreachable: return false;
        default: return true;
    }
}

bool commutative(Opcode op) {
    return op == Opcode::Add || op == Opcode::Mul || op == Opcode::And || op == Opcode::Or || op == Opcode::Xor;
}

std::string key_of(Instr in) {
    in.dest = 0;
    if (commutative(in.op)) {
        const Value& a = in.args[0];
        const Value& b = in.args[1];
        // Order: registers by number, then constants.
        const bool swap = a.is_reg() && b.is_reg() ? a.reg > b.reg : !a.is_reg() && b.is_reg();
        if (swap) std::swap(in.args[0], in.args[1]);
    }
    return to_string(in) + ":" + name_of(in.args.empty() ? Type::Void : in.args[0].type);
}

}  // namespace

bool common_subexpression_elimination(ir::Function& fn) {
    const DominatorTree dominators(fn);
    std::map<std::string, Value> available;
    Replacements replacements;
    bool changed = false;

    struct Frame {
        BlockId block;
        std::size_t next_child = 0;
        std::vector<std::string> added;  ///< Expressions that go out of scope.
    };
    std::vector<Frame> stack;

    const auto enter = [&](BlockId block) {
        Frame frame{block, 0, {}};
        std::vector<Instr> kept;
        for (Instr& in : fn.blocks[block].instrs) {
            for (Value& arg : in.args) arg = resolve(arg, replacements);
            if (eligible(in.op)) {
                std::string key = key_of(in);
                if (const auto found = available.find(key); found != available.end()) {
                    if (in.dest != 0) replacements[in.dest] = found->second;
                    changed = true;
                    continue;
                }
                available.emplace(key, in.dest != 0 ? in.result() : Value{});
                frame.added.push_back(std::move(key));
            }
            kept.push_back(std::move(in));
        }
        fn.blocks[block].instrs = std::move(kept);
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
            for (const std::string& key : frame.added) available.erase(key);
            stack.pop_back();
        }
    }
    // Phi inputs along back edges were visited before their replacement existed.
    replace_uses(fn, replacements);
    return changed;
}

}  // namespace forge::opt
