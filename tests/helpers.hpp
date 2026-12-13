#pragma once

#include <gtest/gtest.h>

#include <string>

#include "forge/ir/irgen.hpp"
#include "forge/ir/verifier.hpp"
#include "forge/lexer/lexer.hpp"
#include "forge/parser/parser.hpp"
#include "forge/semantic/analyzer.hpp"

namespace forge::test {

/// Runs the frontend and lowering on a program that is expected to be valid.
inline ir::Module lower_source(const std::string& text) {
    const SourceFile file("test.fg", text);
    DiagnosticEngine diagnostics;
    const auto tokens = lex(file, diagnostics);
    auto program = parse(tokens, file, diagnostics);
    if (!diagnostics.has_errors()) analyze(program, diagnostics);
    EXPECT_FALSE(diagnostics.has_errors()) << diagnostics.render_all(file);
    if (diagnostics.has_errors()) return {};
    return ir::lower(program);
}

inline std::string joined(const std::vector<std::string>& lines) {
    std::string out;
    for (const auto& line : lines) out += line + "\n";
    return out;
}

/// A program touching every construct the IR generator handles.
inline const char* kKitchenSink = R"(
    fn fill(mut a: [i64; 16]) { for i in 0..16 { a[i] = i * i; } }
    fn mean(a: [i64; 16]) -> f64 {
        let mut total = 0;
        let mut i = 0;
        while i < 16 { total += a[i]; i += 1; }
        total as f64 / 16.0
    }
    fn classify(x: i64) -> i64 {
        if x < 0 { return -1; } else if x == 0 { 0 } else { 1 }
    }
    fn main() -> i64 {
        let mut data = [0; 16];
        fill(data);
        let flags = [true, false];
        let ok = flags[0] && !flags[1] || data[2] > 100;
        for i in 0..16 {
            if i == 3 { continue; }
            if i == 12 { break; }
            print(classify(data[i] - 4));
        }
        print(mean(data));
        print(ok);
        0
    }
)";

}  // namespace forge::test
