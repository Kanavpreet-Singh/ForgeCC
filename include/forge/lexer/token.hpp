#pragma once

#include <cstdint>
#include <string_view>

#include "forge/support/source.hpp"

namespace forge {

enum class TokenKind {
    EndOfFile,
    Identifier,
    IntLiteral,
    FloatLiteral,
    // Keywords
    KwFn, KwLet, KwMut, KwIf, KwElse, KwWhile, KwFor, KwIn,
    KwReturn, KwBreak, KwContinue, KwTrue, KwFalse, KwAs,
    // Delimiters
    LParen, RParen, LBrace, RBrace, LBracket, RBracket,
    Comma, Colon, Semicolon, Arrow, DotDot,
    // Operators
    Plus, Minus, Star, Slash, Percent,
    Assign, PlusAssign, MinusAssign, StarAssign, SlashAssign, PercentAssign,
    EqualEqual, BangEqual, Less, LessEqual, Greater, GreaterEqual,
    Shl, Shr, AmpAmp, PipePipe, Amp, Pipe, Caret, Bang,
};

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    SourceSpan span;
    std::string_view text;    ///< Views the SourceFile, which must outlive the token.
    std::uint64_t int_value = 0;
    double float_value = 0.0;
};

/// Human readable form used in diagnostics, e.g. "`->`" or "identifier".
[[nodiscard]] std::string_view describe(TokenKind kind);

}  // namespace forge
