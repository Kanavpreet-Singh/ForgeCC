#include <gtest/gtest.h>

#include "forge/lexer/lexer.hpp"

using namespace forge;
using K = TokenKind;

namespace {

std::vector<K> kinds(const std::string& text) {
    const SourceFile file("t.fg", text);
    DiagnosticEngine diagnostics;
    std::vector<K> result;
    for (const Token& token : lex(file, diagnostics)) result.push_back(token.kind);
    EXPECT_FALSE(diagnostics.has_errors()) << diagnostics.render_all(file);
    return result;
}

std::string first_error(const std::string& text) {
    const SourceFile file("t.fg", text);
    DiagnosticEngine diagnostics;
    (void)lex(file, diagnostics);
    return diagnostics.has_errors() ? diagnostics.all().front().code : "";
}

}  // namespace

TEST(Lexer, KeywordsAndIdentifiers) {
    EXPECT_EQ(kinds("fn let mut fnord _x i64"),
              (std::vector<K>{K::KwFn, K::KwLet, K::KwMut, K::Identifier, K::Identifier, K::Identifier, K::EndOfFile}));
}

TEST(Lexer, MultiCharacterOperators) {
    EXPECT_EQ(kinds("-> .. == != <= >= << >> && || += -= *= /= %="),
              (std::vector<K>{K::Arrow, K::DotDot, K::EqualEqual, K::BangEqual, K::LessEqual, K::GreaterEqual, K::Shl,
                              K::Shr, K::AmpAmp, K::PipePipe, K::PlusAssign, K::MinusAssign, K::StarAssign,
                              K::SlashAssign, K::PercentAssign, K::EndOfFile}));
}

TEST(Lexer, RangeIsNotAFloat) {
    EXPECT_EQ(kinds("0..10"), (std::vector<K>{K::IntLiteral, K::DotDot, K::IntLiteral, K::EndOfFile}));
}

TEST(Lexer, NumberValues) {
    const SourceFile file("t.fg", "1_000 2.5 1e3");
    DiagnosticEngine diagnostics;
    const auto tokens = lex(file, diagnostics);
    EXPECT_EQ(tokens[0].int_value, 1000u);
    EXPECT_DOUBLE_EQ(tokens[1].float_value, 2.5);
    EXPECT_DOUBLE_EQ(tokens[2].float_value, 1000.0);
}

TEST(Lexer, SkipsComments) {
    EXPECT_EQ(kinds("1 // two\n/* three\n */ 4"), (std::vector<K>{K::IntLiteral, K::IntLiteral, K::EndOfFile}));
}

TEST(Lexer, ReportsErrors) {
    EXPECT_EQ(first_error("let $ = 1;"), "E0001");
    EXPECT_EQ(first_error("/* open"), "E0002");
    EXPECT_EQ(first_error("12abc"), "E0003");
    EXPECT_EQ(first_error("99999999999999999999"), "E0004");
}
