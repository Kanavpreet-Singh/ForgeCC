#include "forge/ir/analysis.hpp"
#include "helpers.hpp"

using namespace forge;
using namespace forge::test;

TEST(IrGen, LowersToVerifiableIr) {
    const ir::Module module = lower_source(kKitchenSink);
    ASSERT_EQ(module.functions.size(), 4u);
    EXPECT_EQ(joined(ir::verify(module)), "") << ir::to_string(module);
}

TEST(IrGen, StraightLineCode) {
    const ir::Module module = lower_source("fn main() -> i64 { let a = 2; a * 3 }");
    EXPECT_EQ(ir::to_string(module.functions[0]),
              "fn @main() -> i64 {\n"
              "bb0:\n"
              "  %1 = alloca 1\n"
              "  store %1, 2\n"
              "  %2 = load.i64 %1\n"
              "  %3 = mul.i64 %2, 3\n"
              "  ret %3\n"
              "}\n");
}

TEST(IrGen, DropsCodeAfterReturn) {
    const ir::Module module = lower_source("fn main() -> i64 { return 1; print(2); 3 }");
    EXPECT_EQ(module.functions[0].blocks.size(), 1u);
    EXPECT_EQ(joined(ir::verify(module)), "");
}

TEST(Analysis, DominatorsOfADiamondAndLoop) {
    const ir::Module module =
        lower_source("fn main() -> i64 { let mut x = 0; while x < 3 { if x == 1 { x += 2; } else { x += 1; } } x }");
    const ir::Function& fn = module.functions[0];
    const ir::DominatorTree tree(fn);
    for (ir::BlockId b = 0; b < fn.blocks.size(); ++b) EXPECT_TRUE(tree.dominates(0, b));
    const auto preds = ir::predecessors(fn);
    for (ir::BlockId b = 1; b < fn.blocks.size(); ++b) {
        if (preds[b].size() == 1) {
            EXPECT_EQ(tree.idom(b), preds[b][0]);
        }
    }
}

TEST(Verifier, RejectsBrokenIr) {
    ir::Module module = lower_source("fn main() -> i64 { let a = 2; a * 3 }");
    auto& instrs = module.functions[0].blocks[0].instrs;

    ir::Module no_terminator = module;
    no_terminator.functions[0].blocks[0].instrs.pop_back();
    EXPECT_NE(joined(ir::verify(no_terminator)).find("terminator"), std::string::npos);

    ir::Module use_before_def = module;
    std::swap(use_before_def.functions[0].blocks[0].instrs[2], use_before_def.functions[0].blocks[0].instrs[3]);
    EXPECT_NE(joined(ir::verify(use_before_def)).find("does not dominate"), std::string::npos);

    instrs[3].type = ir::Type::F64;
    EXPECT_NE(joined(ir::verify(module)).find("types are wrong"), std::string::npos);
}
