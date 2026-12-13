#include <algorithm>
#include <set>
#include <utility>

#include "forge/ir/analysis.hpp"
#include "forge/optimizer/passes.hpp"

namespace forge::opt {
namespace {

using namespace ir;

/// Lattice element: unknown so far, a single constant, or varying.
struct Cell {
    enum class State { Unknown, Constant, Varying };
    State state = State::Unknown;
    Value value;

    static Cell constant(Value v) { return {State::Constant, v}; }
    static Cell varying() { return {State::Varying, {}}; }
};

class Propagation {
public:
    explicit Propagation(Function& fn) : fn_(fn), executable_(fn.blocks.size(), false) {}

    bool run() {
        for (const Param& p : fn_.params) cells_[p.reg] = Cell::varying();
        executable_[0] = true;
        const std::vector<BlockId> order = reverse_postorder(fn_);
        // Iterate to a fixed point. Cells only move down the lattice and edges
        // are only added, so this terminates.
        changed_ = true;
        while (changed_) {
            changed_ = false;
            for (const BlockId b : order) {
                if (!executable_[b]) continue;
                for (const Instr& in : fn_.blocks[b].instrs) visit(b, in);
            }
        }
        return rewrite();
    }

private:
    Cell cell_of(const Value& v) const {
        if (v.is_const()) return Cell::constant(v);
        const auto found = cells_.find(v.reg);
        return found == cells_.end() ? Cell{} : found->second;
    }

    void lower(Reg reg, const Cell& next) {
        Cell& cell = cells_[reg];
        if (next.state == Cell::State::Unknown || cell.state == Cell::State::Varying) return;
        if (cell.state == Cell::State::Constant) {
            if (next.state == Cell::State::Constant && cell.value.same(next.value)) return;
            cell = Cell::varying();
        } else {
            cell = next;
        }
        changed_ = true;
    }

    void take(BlockId from, BlockId to) {
        if (!edges_.insert({from, to}).second) return;
        executable_[to] = true;
        changed_ = true;
    }

    void visit(BlockId block, const Instr& in) {
        if (in.op == Opcode::Br) return take(block, in.blocks[0]);
        if (in.op == Opcode::CondBr) {
            const Cell condition = cell_of(in.args[0]);
            if (condition.state == Cell::State::Unknown) return;
            const bool both = condition.state == Cell::State::Varying;
            if (both || condition.value.i != 0) take(block, in.blocks[0]);
            if (both || condition.value.i == 0) take(block, in.blocks[1]);
            return;
        }
        if (in.dest == 0) return;

        if (in.op == Opcode::Phi) {
            Cell result;
            for (std::size_t i = 0; i < in.args.size(); ++i) {
                if (edges_.count({in.blocks[i], block}) == 0) continue;
                const Cell incoming = cell_of(in.args[i]);
                if (incoming.state == Cell::State::Unknown) continue;
                if (result.state == Cell::State::Unknown) {
                    result = incoming;
                } else if (incoming.state == Cell::State::Varying || !result.value.same(incoming.value)) {
                    result = Cell::varying();
                }
            }
            return lower(in.dest, result);
        }

        switch (in.op) {
            case Opcode::Load:
            case Opcode::Alloca:
            case Opcode::ElemAddr:
            case Opcode::Call: return lower(in.dest, Cell::varying());
            default: break;
        }
        Instr constant = in;
        for (Value& arg : constant.args) {
            const Cell cell = cell_of(arg);
            if (cell.state == Cell::State::Unknown) return;
            if (cell.state == Cell::State::Varying) return lower(in.dest, Cell::varying());
            arg = cell.value;
        }
        const auto value = evaluate(constant);
        lower(in.dest, value ? Cell::constant(*value) : Cell::varying());
    }

    bool rewrite() {
        Replacements replacements;
        for (const auto& [reg, cell] : cells_) {
            if (cell.state == Cell::State::Constant) replacements[reg] = cell.value;
        }
        bool changed = !replacements.empty();
        for (Block& block : fn_.blocks) {
            auto& instrs = block.instrs;
            instrs.erase(std::remove_if(instrs.begin(), instrs.end(),
                                        [&](const Instr& in) {
                                            return in.dest != 0 && replacements.count(in.dest) != 0;
                                        }),
                         instrs.end());
        }
        replace_uses(fn_, replacements);
        // Turn branches with a known direction into jumps and drop dead blocks.
        changed = simplify_cfg(fn_) || changed;
        return changed;
    }

    Function& fn_;
    std::unordered_map<Reg, Cell> cells_;
    std::vector<bool> executable_;
    std::set<std::pair<BlockId, BlockId>> edges_;
    bool changed_ = false;
};

}  // namespace

bool constant_propagation(ir::Function& fn) { return Propagation(fn).run(); }

}  // namespace forge::opt
