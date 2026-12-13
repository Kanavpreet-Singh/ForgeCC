#include <gtest/gtest.h>

#include "forge/lexer/lexer.hpp"
#include "forge/parser/parser.hpp"
#include "forge/semantic/analyzer.hpp"
#include "forge/support/suggest.hpp"

using namespace forge;

namespace {

/// Error codes reported for a program, in order.
std::vector<std::string> errors(const std::string& text) {
    const SourceFile file("t.fg", text);
    DiagnosticEngine diagnostics;
    const auto tokens = lex(file, diagnostics);
    auto program = parse(tokens, file, diagnostics);
    EXPECT_FALSE(diagnostics.has_errors()) << "syntax error:\n" << diagnostics.render_all(file);
    analyze(program, diagnostics);
    std::vector<std::string> codes;
    for (const auto& d : diagnostics.all()) {
        if (d.severity == Severity::Error) codes.push_back(d.code);
    }
    return codes;
}

/// Wraps statements in a `main` so tests stay short.
std::vector<std::string> in_main(const std::string& body) {
    return errors("fn main() -> i64 { " + body + " return 0; }");
}

using Codes = std::vector<std::string>;

}  // namespace

TEST(Semantic, AcceptsAValidProgram) {
    EXPECT_EQ(errors(R"(
        fn fill(mut a: [i64; 4]) { for i in 0..4 { a[i] = i * i; } }
        fn sum(a: [i64; 4]) -> i64 { let mut s = 0; for i in 0..4 { s += a[i]; } s }
        fn pick(c: bool) -> i64 { if c { 1 } else { return 2; } }
        fn spin() -> i64 { while true {} }
        fn main() -> i64 {
            let mut data = [0; 4];
            fill(data);
            let x = sum(data) as f64 * 0.5;
            print(x);
            pick(x > 1.0)
        }
    )"),
              Codes{});
}

TEST(Semantic, NameResolution) {
    EXPECT_EQ(in_main("print(nope);"), Codes{"E0021"});
    EXPECT_EQ(in_main("{ let a = 1; } print(a);"), Codes{"E0021"});
    EXPECT_EQ(in_main("let a = 1; let a = 2;"), Codes{"E0202"});
    EXPECT_EQ(in_main("let a = 1; { let a = 2.0; print(a); }"), Codes{});
    EXPECT_EQ(errors("fn f() {} fn f() {} fn main() -> i64 { 0 }"), Codes{"E0201"});
    EXPECT_EQ(in_main("missing();"), Codes{"E0211"});
}

TEST(Semantic, TypeRules) {
    EXPECT_EQ(in_main("let a = 1 + 2.0;"), Codes{"E0203"});
    EXPECT_EQ(in_main("let a: bool = 1;"), Codes{"E0203"});
    EXPECT_EQ(in_main("let a = 1.5 % 2.0;"), Codes{"E0203"});
    EXPECT_EQ(in_main("if 1 {}"), Codes{"E0203"});
    EXPECT_EQ(in_main("let a = 1.5 as bool;"), Codes{"E0205"});
    EXPECT_EQ(in_main("let a = print(1);"), Codes{"E0206"});
    EXPECT_EQ(in_main("let a = if true { 1 } else { false };"), Codes{"E0218"});
}

TEST(Semantic, IntegerLiteralRange) {
    EXPECT_EQ(in_main("let a = -9223372036854775808;"), Codes{});
    EXPECT_EQ(in_main("let a = 9223372036854775808;"), Codes{"E0204"});
}

TEST(Semantic, ReturnsAndCalls) {
    EXPECT_EQ(errors("fn f(c: bool) -> i64 { if c { return 1; } } fn main() -> i64 { 0 }"), Codes{"E0208"});
    EXPECT_EQ(errors("fn f() -> i64 { true } fn main() -> i64 { 0 }"), Codes{"E0203"});
    EXPECT_EQ(errors("fn f(a: i64) {} fn main() -> i64 { f(); 0 }"), Codes{"E0212"});
    EXPECT_EQ(errors("fn f(a: i64) {} fn main() -> i64 { f(true); 0 }"), Codes{"E0203"});
    EXPECT_EQ(errors("fn f() {}"), Codes{"E0210"});
    EXPECT_EQ(errors("fn main() {}"), Codes{"E0210"});
}

TEST(Semantic, MutabilityAndLoops) {
    EXPECT_EQ(in_main("let a = 1; a = 2;"), Codes{"E0216"});
    EXPECT_EQ(in_main("let a = [1, 2]; a[0] = 2;"), Codes{"E0216"});
    EXPECT_EQ(in_main("for i in 0..3 { i = 1; }"), Codes{"E0216"});
    EXPECT_EQ(in_main("break;"), Codes{"E0217"});
}

TEST(Semantic, ArrayRules) {
    EXPECT_EQ(in_main("let a = [1, 2]; let b = a;"), Codes{"E0209"});
    EXPECT_EQ(in_main("let a = [1, 2]; let b = a[2];"), Codes{"E0215"});
    EXPECT_EQ(in_main("let a = 1; let b = a[0];"), Codes{"E0214"});
    EXPECT_EQ(errors("fn f(mut a: [i64; 2]) {} fn main() -> i64 { let a = [1, 2]; f(a); 0 }"), Codes{"E0213"});
    EXPECT_EQ(errors("fn f(a: [i64; 3]) {} fn main() -> i64 { let a = [1, 2]; f(a); 0 }"), Codes{"E0203"});
}

TEST(Semantic, SuggestsSimilarNames) {
    EXPECT_EQ(edit_distance("total", "totl"), 1u);
    EXPECT_EQ(closest_match("totl", {"result", "total"}), "total");
    EXPECT_EQ(closest_match("zzz", {"result", "total"}), "");
}
