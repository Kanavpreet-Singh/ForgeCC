#include <algorithm>

#include "forge/optimizer/pass_manager.hpp"
#include "forge/optimizer/passes.hpp"
#include "helpers.hpp"

using namespace forge;
using namespace forge::test;

namespace {

ir::Module optimize(const std::string& source, opt::Level level) {
    ir::Module module = lower_source(source);
    auto manager = opt::PassManager::for_level(level);
    // The IR must stay valid after every single pass, not only at the end.
    manager.set_observer([&](const std::string& pass, const ir::Function&) {
        EXPECT_EQ(joined(ir::verify(module)), "") << "after " << pass << "\n" << ir::to_string(module);
    });
    manager.run(module);
    return module;
}

int count(const ir::Function& fn, ir::Opcode op) {
    int total = 0;
    for (const auto& block : fn.blocks) {
        total += static_cast<int>(
            std::count_if(block.instrs.begin(), block.instrs.end(), [&](const auto& in) { return in.op == op; }));
    }
    return total;
}

std::string body(const std::string& source, opt::Level level = opt::Level::O2) {
    return ir::to_string(optimize(source, level).functions[0]);
}

}  // namespace

TEST(Mem2Reg, BuildsPhiAtAJoin) {
    ir::Module module =
        lower_source("fn main() -> i64 { let mut x = 1; let c = true; if c { x = 2; } else { x = 3; } x }");
    ir::Function& fn = module.functions[0];
    EXPECT_TRUE(opt::mem2reg(fn));
    EXPECT_EQ(count(fn, ir::Opcode::Alloca), 0);
    EXPECT_EQ(count(fn, ir::Opcode::Load), 0);
    EXPECT_EQ(count(fn, ir::Opcode::Phi), 1);
    EXPECT_EQ(joined(ir::verify(module)), "");
}

TEST(Mem2Reg, LoopVariablesGetPhisInTheHeader) {
    ir::Module module = lower_source("fn main() -> i64 { let mut s = 0; for i in 0..10 { s += i; } s }");
    EXPECT_TRUE(opt::mem2reg(module.functions[0]));
    EXPECT_EQ(count(module.functions[0], ir::Opcode::Phi), 2);
    EXPECT_EQ(joined(ir::verify(module)), "");
}

TEST(Passes, ConstantsFoldAcrossBranches) {
    EXPECT_EQ(body("fn main() -> i64 { let a = 2 * 3; let mut b = 0; if a > 5 { b = a + 1; } else { b = 100; } b }"),
              "fn @main() -> i64 {\nbb0:\n  ret 7\n}\n");
}

TEST(Passes, ConstantPropagationThroughLoops) {
    // `k` stays 4 around the loop, which plain folding cannot see.
    const auto module = optimize(
        "fn main() -> i64 { let mut k = 4; let mut s = 0; for i in 0..3 { s += k; k = 4; } print(s); k }",
        opt::Level::O2);
    EXPECT_NE(ir::to_string(module).find("ret 4"), std::string::npos) << ir::to_string(module);
}

TEST(Passes, TrappingDivisionIsKept) {
    const auto module = optimize("fn main() -> i64 { let unused = 1 / 0; 0 }", opt::Level::O2);
    EXPECT_EQ(count(module.functions[0], ir::Opcode::Div), 1);
}

TEST(Passes, DeadCodeIsRemovedButCallsStay) {
    const auto module = optimize(
        "fn f() -> i64 { print(1); 2 } fn main() -> i64 { let a = f(); let b = 5 * a; 0 }", opt::Level::O2);
    EXPECT_EQ(count(module.functions[1], ir::Opcode::Call), 1);
    EXPECT_EQ(count(module.functions[1], ir::Opcode::Mul), 0);
    EXPECT_EQ(count(module.functions[1], ir::Opcode::Shl), 0);
}

TEST(Passes, CommonSubexpressionsAreShared) {
    const auto module =
        optimize("fn f(a: i64, b: i64) -> i64 { (a + b) * (b + a) } fn main() -> i64 { f(1, 2) }", opt::Level::O2);
    EXPECT_EQ(count(module.functions[0], ir::Opcode::Add), 1) << ir::to_string(module);
}

TEST(Passes, AlgebraicIdentities) {
    const auto module = optimize("fn f(a: i64) -> i64 { (a + 0) * 8 - (a - a) } fn main() -> i64 { f(1) }",
                                 opt::Level::O2);
    EXPECT_EQ(ir::to_string(module.functions[0]),
              "fn @f(%1: i64) -> i64 {\nbb0:\n  %5 = shl.i64 %1, 3\n  ret %5\n}\n")
        << ir::to_string(module);
}

TEST(Passes, FloatIdentitiesStayIeeeCorrect) {
    const auto module = optimize("fn f(x: f64) -> f64 { x + 0.0 } fn main() -> i64 { print(f(1.0)); 0 }",
                                 opt::Level::O2);
    EXPECT_EQ(count(module.functions[0], ir::Opcode::FAdd), 1);
}

TEST(Passes, EveryLevelKeepsTheIrValid) {
    for (const auto level : {opt::Level::O0, opt::Level::O1, opt::Level::O2}) {
        const auto module = optimize(kKitchenSink, level);
        EXPECT_EQ(joined(ir::verify(module)), "") << ir::to_string(module);
    }
}
