#include <gtest/gtest.h>

#include "forge/lexer/lexer.hpp"
#include "forge/parser/parser.hpp"

using namespace forge;

namespace {

struct Parsed {
    ast::Program program;
    DiagnosticEngine diagnostics;
    std::vector<std::string> codes() const {
        std::vector<std::string> result;
        for (const auto& d : diagnostics.all()) result.push_back(d.code);
        return result;
    }
};

Parsed run(const std::string& text) {
    const SourceFile file("t.fg", text);
    Parsed out;
    const auto tokens = lex(file, out.diagnostics);
    out.program = parse(tokens, file, out.diagnostics);
    return out;
}

/// Tree of the tail expression of `fn f() { <expr> }`, without the wrapper.
std::string tree(const std::string& expr) {
    Parsed out = run("fn f() { " + expr + " }");
    EXPECT_FALSE(out.diagnostics.has_errors()) << expr;
    const std::string dump = ast::dump(out.program);
    const std::size_t tail = dump.find("tail\n");
    return tail == std::string::npos ? dump : dump.substr(tail + 5);
}

}  // namespace

TEST(Parser, MultiplicationBindsTighterThanAddition) {
    EXPECT_EQ(tree("1 + 2 * 3"),
              "      binary +\n        int 1\n        binary *\n          int 2\n          int 3\n");
}

TEST(Parser, SubtractionIsLeftAssociative) {
    EXPECT_EQ(tree("1 - 2 - 3"),
              "      binary -\n        binary -\n          int 1\n          int 2\n        int 3\n");
}

TEST(Parser, UnaryBindsTighterThanCast) {
    EXPECT_EQ(tree("-1 as f64"), "      cast f64\n        unary -\n          int 1\n");
}

TEST(Parser, ParsesFunctionsAndStatements) {
    const Parsed out = run(R"(
        fn add(a: i64, mut b: [f64; 4]) -> i64 {
            let mut x: i64 = a;
            for i in 0..4 { x += i; b[i] = 1.0; }
            while x > 0 { x -= 1; if x == 2 { break; } else { continue; } }
            return x;
        }
        fn main() -> i64 { 0 }
    )");
    EXPECT_FALSE(out.diagnostics.has_errors());
    ASSERT_EQ(out.program.functions.size(), 2u);
    EXPECT_EQ(out.program.functions[0]->params[1].type.str(), "[f64; 4]");
    EXPECT_EQ(out.program.functions[0]->body->statements.size(), 4u);
}

TEST(Parser, TrailingIfIsTheBlockValue) {
    const Parsed out = run("fn f(c: bool) -> i64 { if c { 1 } else { 2 } }");
    EXPECT_FALSE(out.diagnostics.has_errors());
    EXPECT_TRUE(out.program.functions[0]->body->tail);
}

TEST(Parser, RecoversAndReportsSeveralErrors) {
    const Parsed out = run(R"(
        fn f() {
            let x = ;
            let y = 1
            let z = 2;
        }
        fn g( { }
        fn h() {}
    )");
    EXPECT_EQ(out.codes(), (std::vector<std::string>{"E0101", "E0100", "E0100"}));
    EXPECT_EQ(out.program.functions.size(), 2u);
}

TEST(Parser, RejectsInvalidConstructs) {
    EXPECT_EQ(run("fn f() { 1 = 2; }").codes(), std::vector<std::string>{"E0102"});
    EXPECT_EQ(run("fn f(a: i32) {}").codes().front(), "E0103");
    EXPECT_EQ(run("fn f() { let a = [0; 0]; }").codes(), std::vector<std::string>{"E0105"});
    EXPECT_EQ(run("fn f() { 1 < 2 < 3 }").codes().front(), "E0107");
}

TEST(Parser, LimitsNesting) {
    const Parsed out = run("fn f() { " + std::string(5000, '(') + "1" + std::string(5000, ')') + " }");
    ASSERT_FALSE(out.diagnostics.all().empty());
    EXPECT_EQ(out.diagnostics.all().front().code, "E0106");
}
