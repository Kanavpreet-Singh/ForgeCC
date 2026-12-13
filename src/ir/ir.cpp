#include "forge/ir/ir.hpp"

#include <cstdio>
#include <cstring>

namespace forge::ir {
namespace {

std::string operand(const Value& v) {
    switch (v.kind) {
        case Value::Kind::None: return "?";
        case Value::Kind::Register: return "%" + std::to_string(v.reg);
        case Value::Kind::Int:
            if (v.type == Type::Bool) return v.i != 0 ? "true" : "false";
            return std::to_string(v.i);
        case Value::Kind::Float: {
            char buffer[40];
            std::snprintf(buffer, sizeof buffer, "%.17g", v.f);
            std::string text = buffer;
            if (text.find_first_of(".einf") == std::string::npos) text += ".0";
            return text;
        }
    }
    return "?";
}

std::string label(BlockId id) { return "bb" + std::to_string(id); }

}  // namespace

bool Value::same(const Value& other) const {
    if (kind != other.kind || type != other.type) return false;
    switch (kind) {
        case Kind::None: return true;
        case Kind::Register: return reg == other.reg;
        case Kind::Int: return i == other.i;
        case Kind::Float: return std::memcmp(&f, &other.f, sizeof f) == 0;
    }
    return false;
}

const char* name_of(Opcode op) {
    static constexpr const char* names[] = {
        "add",    "sub",    "mul",    "div",    "rem",    "and",       "or",        "xor",        "shl",
        "shr",    "neg",    "fadd",   "fsub",   "fmul",   "fdiv",      "fneg",      "not",        "cmp.eq",
        "cmp.ne", "cmp.lt", "cmp.le", "cmp.gt", "cmp.ge", "int2float", "float2int", "bool2int",   "alloca",
        "load",   "store",  "elemaddr", "boundscheck", "call", "print", "phi",     "br",         "condbr",
        "ret",    "unreachable"};
    return names[static_cast<int>(op)];
}

const char* name_of(Type type) {
    static constexpr const char* names[] = {"void", "i64", "f64", "bool", "ptr"};
    return names[static_cast<int>(type)];
}

bool Instr::has_side_effects() const {
    switch (op) {
        case Opcode::Store:
        case Opcode::Call:
        case Opcode::Print:
        case Opcode::BoundsCheck:
        case Opcode::Br:
        case Opcode::CondBr:
        case Opcode::Ret:
        case Opcode::Unreachable: return true;
        case Opcode::Div:
        case Opcode::Rem:
            // Division can trap unless the divisor is a constant other than 0 and -1.
            return !(args[1].is_int() && args[1].i != 0 && args[1].i != -1);
        default: return false;
    }
}

std::string to_string(const Instr& in) {
    std::string out;
    if (in.dest != 0) out = "%" + std::to_string(in.dest) + " = ";
    out += name_of(in.op);
    if (in.dest != 0 && in.type != Type::Ptr) out += std::string(".") + name_of(in.type);

    switch (in.op) {
        case Opcode::Alloca: return out + " " + std::to_string(in.imm);
        case Opcode::BoundsCheck: return out + " " + operand(in.args[0]) + ", " + std::to_string(in.imm);
        case Opcode::Call: {
            out += " @" + in.callee + "(";
            for (std::size_t i = 0; i < in.args.size(); ++i) out += (i ? ", " : "") + operand(in.args[i]);
            return out + ")";
        }
        case Opcode::Phi:
            for (std::size_t i = 0; i < in.args.size(); ++i) {
                out += std::string(i ? "," : "") + " [" + operand(in.args[i]) + ", " + label(in.blocks[i]) + "]";
            }
            return out;
        case Opcode::Br: return out + " " + label(in.blocks[0]);
        case Opcode::CondBr:
            return out + " " + operand(in.args[0]) + ", " + label(in.blocks[0]) + ", " + label(in.blocks[1]);
        default:
            for (std::size_t i = 0; i < in.args.size(); ++i) out += (i ? ", " : " ") + operand(in.args[i]);
            return out;
    }
}

std::string to_string(const Function& fn) {
    std::string out = "fn @" + fn.name + "(";
    for (std::size_t i = 0; i < fn.params.size(); ++i) {
        out += (i ? ", %" : "%") + std::to_string(fn.params[i].reg) + ": " + name_of(fn.params[i].type);
    }
    out += std::string(") -> ") + name_of(fn.return_type) + " {\n";
    for (BlockId b = 0; b < fn.blocks.size(); ++b) {
        out += label(b) + ":\n";
        for (const Instr& in : fn.blocks[b].instrs) out += "  " + to_string(in) + "\n";
    }
    return out + "}\n";
}

std::string to_string(const Module& module) {
    std::string out;
    for (const Function& fn : module.functions) out += to_string(fn) + "\n";
    return out;
}

std::string to_dot(const Module& module) {
    std::string out = "digraph cfg {\n  node [shape=box, fontname=\"monospace\"];\n";
    for (const Function& fn : module.functions) {
        out += "  subgraph cluster_" + fn.name + " {\n    label=\"" + fn.name + "\";\n";
        const auto node = [&](BlockId b) { return "\"" + fn.name + "." + label(b) + "\""; };
        for (BlockId b = 0; b < fn.blocks.size(); ++b) {
            std::string text = label(b) + ":\\l";
            for (const Instr& in : fn.blocks[b].instrs) text += "  " + to_string(in) + "\\l";
            out += "    " + node(b) + " [label=\"" + text + "\"];\n";
            if (fn.blocks[b].instrs.empty()) continue;
            const Instr& last = fn.blocks[b].terminator();
            if (last.op == Opcode::Br || last.op == Opcode::CondBr) {
                for (std::size_t i = 0; i < last.blocks.size(); ++i) {
                    out += "    " + node(b) + " -> " + node(last.blocks[i]);
                    if (last.op == Opcode::CondBr) out += i == 0 ? " [label=\"true\"]" : " [label=\"false\"]";
                    out += ";\n";
                }
            }
        }
        out += "  }\n";
    }
    return out + "}\n";
}

}  // namespace forge::ir
