#include <gtest/gtest.h>

#include "forge/support/diagnostics.hpp"

using namespace forge;

TEST(SourceFile, LocatesLinesAndColumns) {
    const SourceFile file("a.fg", "ab\ncd\n");
    EXPECT_EQ(file.locate(0).line, 1u);
    EXPECT_EQ(file.locate(4).line, 2u);
    EXPECT_EQ(file.locate(4).column, 2u);
    EXPECT_EQ(file.line(2), "cd");
}

TEST(SourceFile, StripsCarriageReturns) {
    const SourceFile file("a.fg", "ab\r\ncd");
    EXPECT_EQ(file.line(1), "ab");
}

TEST(Diagnostics, RendersCaretsUnderTheSpan) {
    const SourceFile file("example.fg", "fn main() -> i64 {\n    return total;\n}\n");
    DiagnosticEngine engine;
    engine.error("E0021", {30, 35}, "undefined variable `total`")
        .with_label("not found in this scope")
        .with_help("declare it first");

    EXPECT_EQ(engine.render(file, engine.all().front()),
              "error[E0021]: undefined variable `total`\n"
              "  --> example.fg:2:12\n"
              "  |\n"
              "2 |     return total;\n"
              "  |            ^^^^^ not found in this scope\n"
              "\nhelp: declare it first\n");
    EXPECT_TRUE(engine.has_errors());
}

TEST(Diagnostics, WarningsAreNotErrors) {
    DiagnosticEngine engine;
    engine.warning("W0001", {0, 1}, "unused");
    EXPECT_FALSE(engine.has_errors());
}
