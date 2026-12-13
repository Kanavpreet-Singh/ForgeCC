#include "forge/ast/type.hpp"

namespace forge {
namespace {

const char* name_of(TypeKind kind) {
    switch (kind) {
        case TypeKind::Error: return "<error>";
        case TypeKind::Never: return "!";
        case TypeKind::Unit: return "()";
        case TypeKind::I64: return "i64";
        case TypeKind::F64: return "f64";
        case TypeKind::Bool: return "bool";
        case TypeKind::Array: return "array";
    }
    return "?";
}

}  // namespace

std::string Type::str() const {
    if (!is_array()) return name_of(kind);
    return std::string("[") + name_of(element) + "; " + std::to_string(length) + "]";
}

}  // namespace forge
