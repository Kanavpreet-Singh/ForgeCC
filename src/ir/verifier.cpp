#include "forge/ir/verifier.hpp"

#include <algorithm>
#include <unordered_map>

#include "forge/ir/analysis.hpp"

namespace forge::ir {
namespace {

struct Definition {
    BlockId block = 0;
    std::size_t index = 0;  ///< 0 for parameters, instruction index + 1 otherwise.
    Type type = Type::Void;
};

class Verifier {
public:
    Verifier(const Module& module, const Function& fn, std::vector<std::string>& errors)
        : module_(module), fn_(fn), errors_(errors) {}

    void run() {
        if (fn_.blocks.empty()) return fail("function has no blocks");
        if (!check_structure()) return;
        collect_definitions();
        const DominatorTree dominators(fn_);
        const auto preds = predecessors(fn_);
        if (!preds[0].empty()) fail("the entry block has predecessors");

        for (BlockId b = 0; b < fn_.blocks.size(); ++b) {
            for (std::size_t i = 0; i < fn_.blocks[b].instrs.size(); ++i) {
                const Instr& in = fn_.blocks[b].instrs[i];
                if (in.op == Opcode::Phi) check_phi_edges(b, in, preds[b]);
                check_uses(dominators, b, i, in);
                check_types(in);
            }
        }
    }

private:
    void fail(const std::string& message) { errors_.push_back("@" + fn_.name + ": " + message); }
    void fail(const Instr& in, const std::string& message) { fail(message + " in `" + to_string(in) + "`"); }

    bool check_structure() {
        const std::size_t before = errors_.size();
        for (BlockId b = 0; b < fn_.blocks.size(); ++b) {
            const auto& instrs = fn_.blocks[b].instrs;
            const std::string where = "bb" + std::to_string(b);
            if (instrs.empty() || !instrs.back().is_terminator()) {
                fail(where + " does not end in a terminator");
                continue;
            }
            bool past_phis = false;
            for (std::size_t i = 0; i < instrs.size(); ++i) {
                if (instrs[i].is_terminator() && i + 1 != instrs.size()) fail(where + " has a terminator mid-block");
                if (instrs[i].op != Opcode::Phi) {
                    past_phis = true;
                } else if (past_phis) {
                    fail(where + " has a phi after a non-phi instruction");
                }
                for (const BlockId target : instrs[i].blocks) {
                    if (target >= fn_.blocks.size()) fail(instrs[i], "block reference out of range");
                }
            }
        }
        return errors_.size() == before;
    }

    void collect_definitions() {
        for (const Param& param : fn_.params) define(param.reg, {0, 0, param.type});
        for (BlockId b = 0; b < fn_.blocks.size(); ++b) {
            for (std::size_t i = 0; i < fn_.blocks[b].instrs.size(); ++i) {
                const Instr& in = fn_.blocks[b].instrs[i];
                if (in.dest != 0) define(in.dest, {b, i + 1, in.type});
            }
        }
    }

    void define(Reg reg, Definition definition) {
        if (reg >= fn_.next_reg) fail("register %" + std::to_string(reg) + " was never allocated");
        if (!definitions_.emplace(reg, definition).second) {
            fail("register %" + std::to_string(reg) + " is defined more than once");
        }
    }

    void check_phi_edges(BlockId, const Instr& in, const std::vector<BlockId>& preds) {
        std::vector<BlockId> incoming = in.blocks;
        std::vector<BlockId> expected = preds;
        std::sort(incoming.begin(), incoming.end());
        std::sort(expected.begin(), expected.end());
        if (incoming != expected || in.args.size() != in.blocks.size()) {
            fail(in, "phi inputs do not match the block's predecessors");
        }
    }

    void check_uses(const DominatorTree& dominators, BlockId block, std::size_t index, const Instr& in) {
        for (std::size_t a = 0; a < in.args.size(); ++a) {
            const Value& arg = in.args[a];
            if (!arg.is_reg()) continue;
            const auto found = definitions_.find(arg.reg);
            if (found == definitions_.end()) {
                fail(in, "use of undefined register %" + std::to_string(arg.reg));
                continue;
            }
            const Definition& def = found->second;
            if (def.type != arg.type) fail(in, "operand type differs from the definition of %" + std::to_string(arg.reg));
            if (dominators.idom(block) == kNoBlock) continue;  // Unreachable code.
            // A phi input is used at the end of the matching predecessor.
            const bool phi = in.op == Opcode::Phi && a < in.blocks.size();
            const BlockId use_block = phi ? in.blocks[a] : block;
            if (phi && dominators.idom(use_block) == kNoBlock) continue;
            const bool ok = def.block == use_block ? phi || def.index <= index
                                                   : dominators.dominates(def.block, use_block);
            if (!ok) fail(in, "definition of %" + std::to_string(arg.reg) + " does not dominate its use");
        }
    }

    bool args_are(const Instr& in, std::initializer_list<Type> types) {
        if (in.args.size() != types.size()) return false;
        return std::equal(types.begin(), types.end(), in.args.begin(),
                          [](Type type, const Value& v) { return v.type == type; });
    }

    void check_types(const Instr& in) {
        using T = Type;
        const auto want = [&](bool ok) {
            if (!ok) fail(in, "operand or result types are wrong");
        };
        switch (in.op) {
            case Opcode::Add:
            case Opcode::Sub:
            case Opcode::Mul:
            case Opcode::Div:
            case Opcode::Rem:
            case Opcode::And:
            case Opcode::Or:
            case Opcode::Xor:
            case Opcode::Shl:
            case Opcode::Shr: want(in.type == T::I64 && args_are(in, {T::I64, T::I64})); break;
            case Opcode::Neg: want(in.type == T::I64 && args_are(in, {T::I64})); break;
            case Opcode::FAdd:
            case Opcode::FSub:
            case Opcode::FMul:
            case Opcode::FDiv: want(in.type == T::F64 && args_are(in, {T::F64, T::F64})); break;
            case Opcode::FNeg: want(in.type == T::F64 && args_are(in, {T::F64})); break;
            case Opcode::Not: want(in.type == T::Bool && args_are(in, {T::Bool})); break;
            case Opcode::CmpEq:
            case Opcode::CmpNe:
            case Opcode::CmpLt:
            case Opcode::CmpLe:
            case Opcode::CmpGt:
            case Opcode::CmpGe:
                want(in.type == T::Bool && in.args.size() == 2 && in.args[0].type == in.args[1].type);
                break;
            case Opcode::IntToFloat: want(in.type == T::F64 && args_are(in, {T::I64})); break;
            case Opcode::FloatToInt: want(in.type == T::I64 && args_are(in, {T::F64})); break;
            case Opcode::BoolToInt: want(in.type == T::I64 && args_are(in, {T::Bool})); break;
            case Opcode::Alloca: want(in.type == T::Ptr && in.args.empty() && in.imm > 0); break;
            case Opcode::Load: want(in.type != T::Void && args_are(in, {T::Ptr})); break;
            case Opcode::Store: want(in.args.size() == 2 && in.args[0].type == T::Ptr); break;
            case Opcode::ElemAddr: want(in.type == T::Ptr && args_are(in, {T::Ptr, T::I64})); break;
            case Opcode::BoundsCheck: want(args_are(in, {T::I64}) && in.imm > 0); break;
            case Opcode::Print: want(in.args.size() == 1); break;
            case Opcode::Phi:
                for (const Value& v : in.args) want(v.type == in.type);
                break;
            case Opcode::CondBr: want(args_are(in, {T::Bool}) && in.blocks.size() == 2); break;
            case Opcode::Br: want(in.blocks.size() == 1); break;
            case Opcode::Ret:
                want(fn_.return_type == T::Void ? in.args.empty() : args_are(in, {fn_.return_type}));
                break;
            case Opcode::Call: check_call(in); break;
            case Opcode::Unreachable: break;
        }
    }

    void check_call(const Instr& in) {
        const auto callee = std::find_if(module_.functions.begin(), module_.functions.end(),
                                         [&](const Function& f) { return f.name == in.callee; });
        if (callee == module_.functions.end()) return fail(in, "call to unknown function");
        bool ok = callee->params.size() == in.args.size() && callee->return_type == in.type;
        for (std::size_t i = 0; ok && i < in.args.size(); ++i) ok = callee->params[i].type == in.args[i].type;
        if (!ok) fail(in, "call does not match the callee's signature");
    }

    const Module& module_;
    const Function& fn_;
    std::vector<std::string>& errors_;
    std::unordered_map<Reg, Definition> definitions_;
};

}  // namespace

std::vector<std::string> verify(const Module& module) {
    std::vector<std::string> errors;
    for (const Function& fn : module.functions) Verifier(module, fn, errors).run();
    return errors;
}

}  // namespace forge::ir
