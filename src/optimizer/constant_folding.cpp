#include <algorithm>
#include <limits>

#include "forge/optimizer/passes.hpp"

namespace forge::opt {
namespace {

using namespace ir;

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

/// Two's complement wrap-around, matching the generated code.
std::int64_t wrap(std::uint64_t v) { return static_cast<std::int64_t>(v); }

template <typename T>
bool compare(Opcode op, T a, T b) {
    switch (op) {
        case Opcode::CmpEq: return a == b;
        case Opcode::CmpNe: return a != b;
        case Opcode::CmpLt: return a < b;
        case Opcode::CmpLe: return a <= b;
        case Opcode::CmpGt: return a > b;
        default: return a >= b;
    }
}

/// Matches `cvttsd2si`: NaN and out of range values become INT64_MIN.
std::int64_t float_to_int(double v) {
    constexpr double limit = 9223372036854775808.0;
    if (!(v >= -limit && v < limit)) return kMin;
    return static_cast<std::int64_t>(v);
}

}  // namespace

std::optional<ir::Value> evaluate(const ir::Instr& in) {
    if (in.args.empty() || !std::all_of(in.args.begin(), in.args.end(), [](const Value& v) { return v.is_const(); })) {
        return std::nullopt;
    }
    const std::int64_t a = in.args[0].i;
    const std::int64_t b = in.args.size() > 1 ? in.args[1].i : 0;
    const double x = in.args[0].f;
    const double y = in.args.size() > 1 ? in.args[1].f : 0.0;
    const auto ua = static_cast<std::uint64_t>(a);
    const auto ub = static_cast<std::uint64_t>(b);
    const auto integer = [](std::int64_t v) { return Value::int_const(v); };
    const auto real = [](double v) { return Value::float_const(v); };

    switch (in.op) {
        case Opcode::Add: return integer(wrap(ua + ub));
        case Opcode::Sub: return integer(wrap(ua - ub));
        case Opcode::Mul: return integer(wrap(ua * ub));
        case Opcode::Div:
        case Opcode::Rem:
            // These trap at run time and must be left in place.
            if (b == 0 || (a == kMin && b == -1)) return std::nullopt;
            return integer(in.op == Opcode::Div ? a / b : a % b);
        case Opcode::And: return integer(a & b);
        case Opcode::Or: return integer(a | b);
        case Opcode::Xor: return integer(a ^ b);
        case Opcode::Shl: return integer(wrap(ua << (ub & 63)));
        case Opcode::Shr: return integer(a >> (ub & 63));
        case Opcode::Neg: return integer(wrap(0 - ua));
        case Opcode::FAdd: return real(x + y);
        case Opcode::FSub: return real(x - y);
        case Opcode::FMul: return real(x * y);
        case Opcode::FDiv: return real(x / y);
        case Opcode::FNeg: return real(-x);
        case Opcode::Not: return Value::bool_const(a == 0);
        case Opcode::CmpEq:
        case Opcode::CmpNe:
        case Opcode::CmpLt:
        case Opcode::CmpLe:
        case Opcode::CmpGt:
        case Opcode::CmpGe:
            return Value::bool_const(in.args[0].type == Type::F64 ? compare(in.op, x, y) : compare(in.op, a, b));
        case Opcode::IntToFloat: return real(static_cast<double>(a));
        case Opcode::FloatToInt: return integer(float_to_int(x));
        case Opcode::BoolToInt: return integer(a);
        default: return std::nullopt;
    }
}

bool constant_folding(ir::Function& fn) {
    Replacements replacements;
    bool changed = false;
    bool progress = true;
    while (progress) {
        progress = false;
        for (ir::Block& block : fn.blocks) {
            std::vector<ir::Instr> kept;
            kept.reserve(block.instrs.size());
            for (ir::Instr& in : block.instrs) {
                for (ir::Value& arg : in.args) arg = resolve(arg, replacements);
                if (in.dest != 0) {
                    if (const auto value = evaluate(in)) {
                        replacements[in.dest] = *value;
                        changed = progress = true;
                        continue;
                    }
                }
                // A bounds check that is known to pass is dead.
                if (in.op == ir::Opcode::BoundsCheck && in.args[0].is_int() && in.args[0].i >= 0 &&
                    in.args[0].i < in.imm) {
                    changed = progress = true;
                    continue;
                }
                kept.push_back(std::move(in));
            }
            block.instrs = std::move(kept);
        }
    }
    replace_uses(fn, replacements);
    return changed;
}

}  // namespace forge::opt
