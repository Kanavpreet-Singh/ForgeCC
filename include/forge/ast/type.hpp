#pragma once

#include <cstdint>
#include <string>

namespace forge {

enum class TypeKind {
    Error,  ///< Result of an expression that already failed to check.
    Never,  ///< Type of code that does not fall through, such as `return`.
    Unit,
    I64,
    F64,
    Bool,
    Array,
};

/// Value type. Array elements are scalars, so no recursion is needed.
struct Type {
    TypeKind kind = TypeKind::Unit;
    TypeKind element = TypeKind::Unit;  ///< Arrays only.
    std::int64_t length = 0;            ///< Arrays only.

    [[nodiscard]] static Type error() { return {TypeKind::Error}; }
    [[nodiscard]] static Type never() { return {TypeKind::Never}; }
    [[nodiscard]] static Type unit() { return {TypeKind::Unit}; }
    [[nodiscard]] static Type i64() { return {TypeKind::I64}; }
    [[nodiscard]] static Type f64() { return {TypeKind::F64}; }
    [[nodiscard]] static Type boolean() { return {TypeKind::Bool}; }
    [[nodiscard]] static Type array(TypeKind element, std::int64_t length) {
        return {TypeKind::Array, element, length};
    }

    [[nodiscard]] bool is_array() const { return kind == TypeKind::Array; }
    [[nodiscard]] bool is_numeric() const { return kind == TypeKind::I64 || kind == TypeKind::F64; }
    [[nodiscard]] bool is_scalar() const { return is_numeric() || kind == TypeKind::Bool; }

    [[nodiscard]] std::string str() const;

    friend bool operator==(const Type&, const Type&) = default;
};

}  // namespace forge
