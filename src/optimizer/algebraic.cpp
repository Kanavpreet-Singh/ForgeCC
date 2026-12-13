#include <bit>
#include <optional>

#include "forge/optimizer/passes.hpp"

namespace forge::opt {
namespace {

using namespace ir;

bool is_int(const Value& v, std::int64_t expected) { return v.is_int() && v.i == expected; }

/// Returns a simpler value equal to the instruction's result, if one exists.
/// Only identities that hold for every input are used. For f64 that rules out
/// `x + 0.0` (wrong for -0.0) and `x * 0.0` (wrong for NaN and infinity).
std::optional<Value> identity(const Instr& in) {
    if (in.args.size() != 2) return std::nullopt;
    const Value& a = in.args[0];
    const Value& b = in.args[1];
    const bool same = a.is_reg() && a.same(b);
    switch (in.op) {
        case Opcode::Add:
            if (is_int(a, 0)) return b;
            if (is_int(b, 0)) return a;
            break;
        case Opcode::Sub:
            if (is_int(b, 0)) return a;
            if (same) return Value::int_const(0);
            break;
        case Opcode::Mul:
            if (is_int(a, 0) || is_int(b, 0)) return Value::int_const(0);
            if (is_int(a, 1)) return b;
            if (is_int(b, 1)) return a;
            break;
        case Opcode::Div:
            if (is_int(b, 1)) return a;
            break;
        case Opcode::Rem:
            if (is_int(b, 1)) return Value::int_const(0);
            break;
        case Opcode::And:
            if (is_int(a, 0) || is_int(b, 0)) return Value::int_const(0);
            if (is_int(b, -1) || same) return a;
            if (is_int(a, -1)) return b;
            break;
        case Opcode::Or:
            if (is_int(b, 0) || same) return a;
            if (is_int(a, 0)) return b;
            break;
        case Opcode::Xor:
            if (is_int(b, 0)) return a;
            if (is_int(a, 0)) return b;
            if (same) return Value::int_const(0);
            break;
        case Opcode::Shl:
        case Opcode::Shr:
            if (is_int(b, 0)) return a;
            break;
        case Opcode::FMul:
            if (b.is_float() && b.f == 1.0) return a;
            if (a.is_float() && a.f == 1.0) return b;
            break;
        case Opcode::FDiv:
            if (b.is_float() && b.f == 1.0) return a;
            break;
        case Opcode::CmpEq:
        case Opcode::CmpLe:
        case Opcode::CmpGe:
            if (same && a.type != Type::F64) return Value::bool_const(true);
            break;
        case Opcode::CmpNe:
        case Opcode::CmpLt:
        case Opcode::CmpGt:
            if (same && a.type != Type::F64) return Value::bool_const(false);
            break;
        default: break;
    }
    return std::nullopt;
}

/// Rewrites an instruction in place into a cheaper form.
bool strength_reduce(Instr& in) {
    if (in.op != Opcode::Mul) return false;
    if (in.args[0].is_int()) std::swap(in.args[0], in.args[1]);
    if (!in.args[1].is_int()) return false;
    const std::int64_t factor = in.args[1].i;
    if (factor == -1) {
        in.op = Opcode::Neg;
        in.args.pop_back();
        return true;
    }
    if (factor > 1 && std::has_single_bit(static_cast<std::uint64_t>(factor))) {
        in.op = Opcode::Shl;
        in.args[1] = Value::int_const(std::countr_zero(static_cast<std::uint64_t>(factor)));
        return true;
    }
    return false;
}

/// Signed division and remainder by 2^k without `idiv`. An arithmetic shift
/// rounds towards minus infinity, so negative dividends are first biased by
/// 2^k - 1 to round towards zero. Appends the helper instructions to `out` and
/// turns `in` into the final one.
bool reduce_division(ir::Function& fn, Instr& in, std::vector<Instr>& out) {
    if ((in.op != Opcode::Div && in.op != Opcode::Rem) || !in.args[1].is_int()) return false;
    const std::int64_t divisor = in.args[1].i;
    if (divisor <= 1 || !std::has_single_bit(static_cast<std::uint64_t>(divisor))) return false;

    const Value x = in.args[0];
    const auto emit = [&](Opcode op, Value a, Value b) {
        Instr helper;
        helper.op = op;
        helper.type = Type::I64;
        helper.dest = fn.new_reg();
        helper.args = {a, b};
        out.push_back(helper);
        return helper.result();
    };
    const Value sign = emit(Opcode::Shr, x, Value::int_const(63));
    const Value bias = emit(Opcode::And, sign, Value::int_const(divisor - 1));
    const Value biased = emit(Opcode::Add, x, bias);
    if (in.op == Opcode::Div) {
        in.op = Opcode::Shr;
        in.args = {biased, Value::int_const(std::countr_zero(static_cast<std::uint64_t>(divisor)))};
    } else {
        const Value truncated = emit(Opcode::And, biased, Value::int_const(-divisor));
        in.op = Opcode::Sub;
        in.args = {x, truncated};
    }
    return true;
}

}  // namespace

bool algebraic_simplification(ir::Function& fn) {
    Replacements replacements;
    // Operand of each `not` and `neg`, to cancel double negation.
    std::unordered_map<Reg, std::pair<Opcode, Value>> negations;
    bool changed = false;
    for (Block& block : fn.blocks) {
        std::vector<Instr> kept;
        for (Instr& in : block.instrs) {
            for (Value& arg : in.args) arg = resolve(arg, replacements);
            if (in.dest != 0) {
                if (const auto value = identity(in)) {
                    replacements[in.dest] = *value;
                    changed = true;
                    continue;
                }
                if (in.op == Opcode::Not || in.op == Opcode::Neg || in.op == Opcode::FNeg) {
                    if (in.args[0].is_reg()) {
                        const auto found = negations.find(in.args[0].reg);
                        if (found != negations.end() && found->second.first == in.op) {
                            replacements[in.dest] = found->second.second;
                            changed = true;
                            continue;
                        }
                    }
                    negations[in.dest] = {in.op, in.args[0]};
                }
                changed = strength_reduce(in) || changed;
                changed = reduce_division(fn, in, kept) || changed;
            }
            kept.push_back(std::move(in));
        }
        block.instrs = std::move(kept);
    }
    replace_uses(fn, replacements);
    return changed;
}

}  // namespace forge::opt
