#include "forge/backend/isel.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <limits>
#include <optional>
#include <unordered_map>

#include "forge/ir/analysis.hpp"

namespace forge::x86 {
namespace {

constexpr MReg kIntArgs[] = {RDI, RSI, RDX, RCX, R8, R9};
constexpr std::size_t kFloatArgs = 8;

/// Registers a call may overwrite.
std::vector<MReg> caller_saved() {
    std::vector<MReg> regs{RAX, RCX, RDX, RSI, RDI, R8, R9, R10, R11};
    for (MReg r = XMM0; r < kPhysRegs; ++r) regs.push_back(r);
    return regs;
}

RegClass class_for(ir::Type type) { return type == ir::Type::F64 ? RegClass::Xmm : RegClass::Gpr; }

bool fits_imm32(std::int64_t v) {
    return v >= std::numeric_limits<std::int32_t>::min() && v <= std::numeric_limits<std::int32_t>::max();
}

bool is_comparison(ir::Opcode op) { return op >= ir::Opcode::CmpEq && op <= ir::Opcode::CmpGe; }

/// Gives every edge into a block with phis its own predecessor, so copies placed
/// there run only when that edge is taken.
void split_critical_edges(ir::Function& fn) {
    const std::size_t original = fn.blocks.size();
    for (ir::BlockId b = 0; b < original; ++b) {
        if (fn.blocks[b].terminator().op != ir::Opcode::CondBr) continue;
        for (std::size_t edge = 0; edge < 2; ++edge) {
            const ir::BlockId to = fn.blocks[b].terminator().blocks[edge];
            if (fn.blocks[to].instrs.front().op != ir::Opcode::Phi) continue;
            const auto middle = static_cast<ir::BlockId>(fn.blocks.size());
            ir::Instr jump;
            jump.op = ir::Opcode::Br;
            jump.blocks = {to};
            fn.blocks.push_back({{jump}});
            fn.blocks[b].terminator().blocks[edge] = middle;
            for (ir::Instr& phi : fn.blocks[to].instrs) {
                if (phi.op != ir::Opcode::Phi) break;
                std::replace(phi.blocks.begin(), phi.blocks.end(), b, middle);
            }
        }
    }
}

std::vector<int> loop_depths(const ir::Function& fn) {
    std::vector<int> depth(fn.blocks.size(), 0);
    const ir::DominatorTree dominators(fn);
    const auto preds = ir::predecessors(fn);
    for (ir::BlockId header = 0; header < fn.blocks.size(); ++header) {
        std::vector<ir::BlockId> worklist;
        for (const ir::BlockId pred : preds[header]) {
            if (dominators.dominates(header, pred)) worklist.push_back(pred);  // Back edge.
        }
        if (worklist.empty()) continue;
        std::vector<bool> inside(fn.blocks.size(), false);
        inside[header] = true;
        while (!worklist.empty()) {
            const ir::BlockId b = worklist.back();
            worklist.pop_back();
            if (inside[b]) continue;
            inside[b] = true;
            worklist.insert(worklist.end(), preds[b].begin(), preds[b].end());
        }
        for (ir::BlockId b = 0; b < fn.blocks.size(); ++b) depth[b] += inside[b] ? 1 : 0;
    }
    return depth;
}

class Selector {
public:
    Selector(ir::Function& fn, MModule& module) : fn_(fn), module_(module) {}

    MFunction run() {
        out_.name = fn_.name;
        split_critical_edges(fn_);
        count_uses();
        const std::vector<int> depths = loop_depths(fn_);
        out_.blocks.resize(fn_.blocks.size());
        for (ir::BlockId b = 0; b < fn_.blocks.size(); ++b) {
            current_ = &out_.blocks[b];
            current_->successors = ir::successors(fn_.blocks[b]);
            current_->loop_depth = depths[b];
            if (b == 0) parameters();
            block(b);
        }
        return std::move(out_);
    }

private:
    // ---- operands --------------------------------------------------------

    MInst& emit(MOp op, std::vector<MOperand> ops = {}) {
        MInst in;
        in.op = op;
        in.ops = std::move(ops);
        current_->instrs.push_back(std::move(in));
        return current_->instrs.back();
    }

    MReg vreg(ir::Reg reg, ir::Type type) {
        const auto found = vregs_.find(reg);
        if (found != vregs_.end()) return found->second;
        const MReg result = out_.new_vreg(class_for(type));
        vregs_.emplace(reg, result);
        return result;
    }

    MReg dest(const ir::Instr& in) { return vreg(in.dest, in.type); }

    std::int64_t constant_index(double value) {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        const auto found = std::find(module_.constants.begin(), module_.constants.end(), bits);
        if (found != module_.constants.end()) return found - module_.constants.begin();
        module_.constants.push_back(bits);
        return static_cast<std::int64_t>(module_.constants.size() - 1);
    }

    /// Copies any value into `target`.
    void move_into(MReg target, const ir::Value& v) {
        const bool is_float = v.type == ir::Type::F64;
        if (v.is_reg()) {
            emit(is_float ? MOp::MovSD : MOp::Mov, {MOperand::out(target), MOperand::in(vreg(v.reg, v.type))});
        } else if (is_float) {
            emit(MOp::LoadConst, {MOperand::out(target), MOperand::immediate(constant_index(v.f))});
        } else {
            emit(MOp::Mov, {MOperand::out(target), MOperand::immediate(v.i)});
        }
    }

    /// The value in a register, materialising constants.
    MReg in_register(const ir::Value& v) {
        if (v.is_reg()) return vreg(v.reg, v.type);
        const MReg temp = out_.new_vreg(class_for(v.type));
        move_into(temp, v);
        return temp;
    }

    /// An integer source operand: a small immediate or a register.
    MOperand source(const ir::Value& v) {
        if (v.is_int() && fits_imm32(v.i)) return MOperand::immediate(v.i);
        return MOperand::in(in_register(v));
    }

    void count_uses() {
        for (const ir::Block& block : fn_.blocks) {
            for (const ir::Instr& in : block.instrs) {
                for (const ir::Value& arg : in.args) {
                    if (arg.is_reg()) ++uses_[arg.reg];
                }
            }
        }
    }

    // ---- function boundaries ---------------------------------------------

    void parameters() {
        std::size_t ints = 0;
        std::size_t floats = 0;
        std::int64_t stack = 0;
        for (const ir::Param& p : fn_.params) {
            const MReg target = vreg(p.reg, p.type);
            if (p.type == ir::Type::F64 && floats < kFloatArgs) {
                emit(MOp::MovSD, {MOperand::out(target), MOperand::in(XMM0 + static_cast<MReg>(floats++))});
            } else if (p.type != ir::Type::F64 && ints < std::size(kIntArgs)) {
                emit(MOp::Mov, {MOperand::out(target), MOperand::in(kIntArgs[ints++])});
            } else if (p.type == ir::Type::F64) {
                const MReg temp = out_.new_vreg(RegClass::Gpr);
                emit(MOp::LoadParam, {MOperand::out(temp), MOperand::immediate(stack++)});
                const MReg slot = out_.new_vreg(RegClass::Gpr);
                const std::int64_t index = out_.alloca_slots++;
                emit(MOp::Lea, {MOperand::out(slot), MOperand::immediate(index)});
                emit(MOp::Store, {MOperand::in(slot), MOperand::in(temp)});
                emit(MOp::LoadSD, {MOperand::out(target), MOperand::in(slot)});
            } else {
                emit(MOp::LoadParam, {MOperand::out(target), MOperand::immediate(stack++)});
            }
        }
    }

    void call(const std::string& symbol, const std::vector<ir::Value>& args, const ir::Instr* result) {
        struct RegisterArg {
            MReg target;
            const ir::Value* value;
        };
        std::vector<RegisterArg> in_registers;
        std::size_t ints = 0;
        std::size_t floats = 0;
        std::int64_t stack = 0;
        // Stack arguments are written first, while the argument registers are free.
        for (const ir::Value& v : args) {
            const bool is_float = v.type == ir::Type::F64;
            if (is_float && floats < kFloatArgs) {
                in_registers.push_back({XMM0 + static_cast<MReg>(floats++), &v});
            } else if (!is_float && ints < std::size(kIntArgs)) {
                in_registers.push_back({kIntArgs[ints++], &v});
            } else {
                const MReg value = in_register(v);
                emit(is_float ? MOp::StoreArgSD : MOp::StoreArg,
                     {MOperand::immediate(stack++), MOperand::in(value)});
            }
        }
        out_.outgoing_slots = std::max(out_.outgoing_slots, stack);

        std::vector<MReg> used;
        for (const RegisterArg& arg : in_registers) {
            move_into(arg.target, *arg.value);
            used.push_back(arg.target);
        }
        MInst& in = emit(MOp::Call);
        in.symbol = symbol;
        in.implicit_uses = std::move(used);
        in.implicit_defs = caller_saved();

        if (result != nullptr && result->dest != 0) {
            const bool is_float = result->type == ir::Type::F64;
            emit(is_float ? MOp::MovSD : MOp::Mov,
                 {MOperand::out(dest(*result)), MOperand::in(is_float ? XMM0 : RAX)});
        }
    }

    // ---- comparisons -----------------------------------------------------

    /// Sets the flags for a comparison and returns the condition that means
    /// "true". Empty for f64 (in)equality, which needs two flags.
    std::optional<Cond> compare(const ir::Instr& in) {
        const ir::Value& a = in.args[0];
        const ir::Value& b = in.args[1];
        if (a.type != ir::Type::F64) {
            const MReg lhs = in_register(a);
            const MOperand rhs = source(b);
            emit(MOp::Cmp, {MOperand::in(lhs), rhs});
            switch (in.op) {
                case ir::Opcode::CmpEq: return Cond::E;
                case ir::Opcode::CmpNe: return Cond::NE;
                case ir::Opcode::CmpLt: return Cond::L;
                case ir::Opcode::CmpLe: return Cond::LE;
                case ir::Opcode::CmpGt: return Cond::G;
                default: return Cond::GE;
            }
        }
        const MReg lhs = in_register(a);
        const MReg rhs = in_register(b);
        // "above" conditions are false for unordered operands, so `<` is tested
        // as `>` with the operands swapped to get IEEE behaviour with NaN.
        const bool swap = in.op == ir::Opcode::CmpLt || in.op == ir::Opcode::CmpLe;
        emit(MOp::UComiSD, {MOperand::in(swap ? rhs : lhs), MOperand::in(swap ? lhs : rhs)});
        if (in.op == ir::Opcode::CmpEq || in.op == ir::Opcode::CmpNe) return std::nullopt;
        return in.op == ir::Opcode::CmpLt || in.op == ir::Opcode::CmpGt ? Cond::A : Cond::AE;
    }

    void set_cc(MReg target, Cond cond) { emit(MOp::SetCC, {MOperand::out(target)}).cond = cond; }

    void materialise_comparison(const ir::Instr& in) {
        const auto cond = compare(in);
        const MReg target = dest(in);
        if (cond) return set_cc(target, *cond);
        // ucomisd sets ZF for unordered too; PF tells the cases apart.
        const bool equal = in.op == ir::Opcode::CmpEq;
        const MReg parity = out_.new_vreg(RegClass::Gpr);
        set_cc(target, equal ? Cond::E : Cond::NE);
        set_cc(parity, equal ? Cond::NP : Cond::P);
        emit(equal ? MOp::And : MOp::Or, {MOperand::inout(target), MOperand::in(parity)});
    }

    // ---- instructions ----------------------------------------------------

    void two_address(MOp op, const ir::Instr& in) {
        const MReg target = dest(in);
        const bool is_float = in.type == ir::Type::F64;
        // The source is read first: materialising a constant must not come
        // between the move and the operation.
        const MOperand rhs = is_float ? MOperand::in(in_register(in.args[1])) : source(in.args[1]);
        move_into(target, in.args[0]);
        emit(op, {MOperand::inout(target), rhs});
    }

    void shift(MOp op, const ir::Instr& in) {
        const MReg target = dest(in);
        if (in.args[1].is_int()) {
            move_into(target, in.args[0]);
            emit(op, {MOperand::inout(target), MOperand::immediate(in.args[1].i & 63)});
            return;
        }
        const MReg count = in_register(in.args[1]);
        move_into(target, in.args[0]);
        emit(MOp::Mov, {MOperand::out(RCX), MOperand::in(count)});
        emit(op, {MOperand::inout(target), MOperand::in(RCX)});
    }

    void divide(const ir::Instr& in) {
        const MReg divisor = in_register(in.args[1]);
        move_into(RAX, in.args[0]);
        emit(MOp::DivCheck, {MOperand::in(RAX), MOperand::in(divisor)});
        MInst& extend = emit(MOp::Cqo);
        extend.implicit_uses = {RAX};
        extend.implicit_defs = {RDX};
        MInst& div = emit(MOp::IDiv, {MOperand::in(divisor)});
        div.implicit_uses = {RAX, RDX};
        div.implicit_defs = {RAX, RDX};
        emit(MOp::Mov, {MOperand::out(dest(in)), MOperand::in(in.op == ir::Opcode::Div ? RAX : RDX)});
    }

    void element_address(const ir::Instr& in) {
        const MReg target = dest(in);
        const MReg base = in_register(in.args[0]);
        const ir::Value& index = in.args[1];
        if (index.is_int() && fits_imm32(index.i) && fits_imm32(index.i * 8)) {
            emit(MOp::Mov, {MOperand::out(target), MOperand::in(base)});
            emit(MOp::Add, {MOperand::inout(target), MOperand::immediate(index.i * 8)});
            return;
        }
        move_into(target, index);
        emit(MOp::Shl, {MOperand::inout(target), MOperand::immediate(3)});
        emit(MOp::Add, {MOperand::inout(target), MOperand::in(base)});
    }

    /// Copies all phi inputs for the edge at once: a phi may read another phi's
    /// destination, so the copies are ordered and cycles broken with a temporary.
    void phi_copies(ir::BlockId from, ir::BlockId to) {
        struct Copy {
            MReg target;
            ir::Value source;
            MReg source_reg;  ///< 0 for constants.
        };
        std::vector<Copy> pending;
        for (const ir::Instr& phi : fn_.blocks[to].instrs) {
            if (phi.op != ir::Opcode::Phi) break;
            const auto at = std::find(phi.blocks.begin(), phi.blocks.end(), from);
            assert(at != phi.blocks.end());
            const ir::Value& value = phi.args[static_cast<std::size_t>(at - phi.blocks.begin())];
            const MReg target = vreg(phi.dest, phi.type);
            const MReg source_reg = value.is_reg() ? vreg(value.reg, value.type) : 0;
            if (source_reg != target) pending.push_back({target, value, source_reg});
        }

        const auto copy = [&](const Copy& c) {
            if (c.source_reg == 0) return move_into(c.target, c.source);
            const bool is_float = out_.class_of(c.target) == RegClass::Xmm;
            emit(is_float ? MOp::MovSD : MOp::Mov, {MOperand::out(c.target), MOperand::in(c.source_reg)});
        };
        while (!pending.empty()) {
            const auto ready = std::find_if(pending.begin(), pending.end(), [&](const Copy& c) {
                return std::none_of(pending.begin(), pending.end(),
                                    [&](const Copy& other) { return other.source_reg == c.target; });
            });
            if (ready != pending.end()) {
                copy(*ready);
                pending.erase(ready);
                continue;
            }
            // Every destination is still needed: save one and redirect its readers.
            const MReg blocked = pending.front().target;
            const MReg saved = out_.new_vreg(out_.class_of(blocked));
            copy({saved, {}, blocked});
            for (Copy& c : pending) {
                if (c.source_reg == blocked) c.source_reg = saved;
            }
        }
    }

    void terminator(ir::BlockId b, const ir::Instr& in) {
        if (in.op == ir::Opcode::Br) {
            phi_copies(b, in.blocks[0]);
            emit(MOp::Jmp).target = in.blocks[0];
            return;
        }
        if (in.op == ir::Opcode::CondBr) {
            Cond cond = Cond::NE;
            if (fused_ != nullptr) {
                cond = *compare(*fused_);
            } else {
                const MReg value = in_register(in.args[0]);
                emit(MOp::Test, {MOperand::in(value), MOperand::in(value)});
            }
            MInst& taken = emit(MOp::Jcc);
            taken.cond = cond;
            taken.target = in.blocks[0];
            emit(MOp::Jmp).target = in.blocks[1];
            return;
        }
        if (in.op == ir::Opcode::Ret) {
            std::vector<MReg> used;
            if (!in.args.empty()) {
                const MReg result = in.args[0].type == ir::Type::F64 ? XMM0 : RAX;
                move_into(result, in.args[0]);
                used.push_back(result);
            }
            emit(MOp::Ret).implicit_uses = std::move(used);
            return;
        }
        emit(MOp::Ud2);
    }

    /// An integer or ordered f64 comparison used only by this block's branch can
    /// set the flags right before the jump.
    const ir::Instr* fusable(const ir::Block& block) {
        const ir::Instr& last = block.terminator();
        if (last.op != ir::Opcode::CondBr || !last.args[0].is_reg() || block.instrs.size() < 2) return nullptr;
        const ir::Instr& previous = block.instrs[block.instrs.size() - 2];
        if (previous.dest != last.args[0].reg || !is_comparison(previous.op) || uses_[previous.dest] != 1) {
            return nullptr;
        }
        const bool float_equality = previous.args[0].type == ir::Type::F64 &&
                                    (previous.op == ir::Opcode::CmpEq || previous.op == ir::Opcode::CmpNe);
        return float_equality ? nullptr : &previous;
    }

    void block(ir::BlockId b) {
        const ir::Block& block = fn_.blocks[b];
        fused_ = fusable(block);
        for (const ir::Instr& in : block.instrs) {
            if (&in == fused_ || in.op == ir::Opcode::Phi) continue;
            if (in.is_terminator()) {
                terminator(b, in);
            } else {
                instruction(in);
            }
        }
    }

    void instruction(const ir::Instr& in) {
        using Op = ir::Opcode;
        switch (in.op) {
            case Op::Add: return two_address(MOp::Add, in);
            case Op::Sub: return two_address(MOp::Sub, in);
            case Op::Mul: return two_address(MOp::IMul, in);
            case Op::And: return two_address(MOp::And, in);
            case Op::Or: return two_address(MOp::Or, in);
            case Op::Xor: return two_address(MOp::Xor, in);
            case Op::FAdd: return two_address(MOp::AddSD, in);
            case Op::FSub: return two_address(MOp::SubSD, in);
            case Op::FMul: return two_address(MOp::MulSD, in);
            case Op::FDiv: return two_address(MOp::DivSD, in);
            case Op::Shl: return shift(MOp::Shl, in);
            case Op::Shr: return shift(MOp::Sar, in);
            case Op::Div:
            case Op::Rem: return divide(in);
            case Op::Neg:
                move_into(dest(in), in.args[0]);
                emit(MOp::Neg, {MOperand::inout(dest(in))});
                return;
            case Op::FNeg: {
                const MReg sign = out_.new_vreg(RegClass::Xmm);
                move_into(sign, ir::Value::float_const(-0.0));
                move_into(dest(in), in.args[0]);
                emit(MOp::XorPD, {MOperand::inout(dest(in)), MOperand::in(sign)});
                return;
            }
            case Op::Not:
                move_into(dest(in), in.args[0]);
                emit(MOp::Xor, {MOperand::inout(dest(in)), MOperand::immediate(1)});
                return;
            case Op::CmpEq:
            case Op::CmpNe:
            case Op::CmpLt:
            case Op::CmpLe:
            case Op::CmpGt:
            case Op::CmpGe: return materialise_comparison(in);
            case Op::IntToFloat:
                emit(MOp::CvtSI2SD, {MOperand::out(dest(in)), MOperand::in(in_register(in.args[0]))});
                return;
            case Op::FloatToInt:
                emit(MOp::CvtTSD2SI, {MOperand::out(dest(in)), MOperand::in(in_register(in.args[0]))});
                return;
            case Op::BoolToInt: return move_into(dest(in), in.args[0]);
            case Op::Alloca: {
                // The slot with the highest index has the lowest address.
                out_.alloca_slots += in.imm;
                emit(MOp::Lea, {MOperand::out(dest(in)), MOperand::immediate(out_.alloca_slots - 1)});
                return;
            }
            case Op::Load: {
                const MReg address = in_register(in.args[0]);
                emit(in.type == ir::Type::F64 ? MOp::LoadSD : MOp::Load,
                     {MOperand::out(dest(in)), MOperand::in(address)});
                return;
            }
            case Op::Store: {
                const MReg address = in_register(in.args[0]);
                const ir::Value& value = in.args[1];
                if (value.type == ir::Type::F64) {
                    emit(MOp::StoreSD, {MOperand::in(address), MOperand::in(in_register(value))});
                } else {
                    emit(MOp::Store, {MOperand::in(address), source(value)});
                }
                return;
            }
            case Op::ElemAddr: return element_address(in);
            case Op::BoundsCheck:
                emit(MOp::BoundsCheck,
                     {MOperand::in(in_register(in.args[0])), MOperand::immediate(in.imm)});
                return;
            case Op::Call: return call("fg_" + in.callee, in.args, &in);
            case Op::Print: {
                const ir::Type type = in.args[0].type;
                const char* symbol = type == ir::Type::F64    ? "forge_print_f64"
                                     : type == ir::Type::Bool ? "forge_print_bool"
                                                              : "forge_print_i64";
                return call(symbol, in.args, nullptr);
            }
            case Op::Phi:
            case Op::Br:
            case Op::CondBr:
            case Op::Ret:
            case Op::Unreachable: return;
        }
    }

    ir::Function& fn_;
    MModule& module_;
    MFunction out_;
    MBlock* current_ = nullptr;
    const ir::Instr* fused_ = nullptr;
    std::unordered_map<ir::Reg, MReg> vregs_;
    std::unordered_map<ir::Reg, int> uses_;
};

}  // namespace

MModule select_instructions(ir::Module module) {
    MModule result;
    for (ir::Function& fn : module.functions) result.functions.push_back(Selector(fn, result).run());
    return result;
}

}  // namespace forge::x86
