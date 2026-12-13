// Checks allocator output against interference recomputed independently.
#include <algorithm>

#include "forge/backend/isel.hpp"
#include "forge/backend/liveness.hpp"
#include "forge/backend/regalloc.hpp"
#include "forge/optimizer/pass_manager.hpp"
#include "helpers.hpp"

using namespace forge;
using namespace forge::test;
using namespace forge::x86;

namespace {

const char* kPressure = R"(
    fn id(x: i64) -> i64 { x }
    fn main() -> i64 {
        let a = id(1); let b = id(2); let c = id(3); let d = id(4); let e = id(5);
        let f = id(6); let g = id(7); let h = id(8); let i = id(9); let j = id(10);
        let k = id(11); let l = id(12); let m = id(13); let n = id(14); let o = id(15);
        let mut acc = 0;
        for r in 0..3 { acc += a*b + c*d + e*f + g*h + i*j + k*l + m*n + o + id(a / (b + r)) + (c << d); }
        acc
    }
)";

MModule select(const std::string& source, opt::Level level) {
    ir::Module module = lower_source(source);
    opt::PassManager::for_level(level).run(module);
    return select_instructions(std::move(module));
}

/// Empty if every value keeps its own location for as long as it is live.
std::string conflicts(const MFunction& fn, const Assignment& assignment) {
    // Physical registers are their own location; spill slots follow them.
    const auto location = [&](MReg r) -> std::int64_t {
        if (!is_virtual(r)) return r;
        const Location& at = assignment[r - kPhysRegs];
        return at.reg ? static_cast<std::int64_t>(*at.reg) : 1000 + at.slot;
    };
    const Liveness liveness = compute_liveness(fn);
    for (std::size_t b = 0; b < fn.blocks.size(); ++b) {
        RegSet live = liveness.live_out[b];
        const auto& instrs = fn.blocks[b].instrs;
        for (std::size_t i = instrs.size(); i-- > 0;) {
            const MInst& in = instrs[i];
            std::string problem;
            for_each_def(in, [&](MReg d) {
                live.for_each([&](MReg other) {
                    const bool copy = in.is_move() && other == in.ops[1].reg;
                    if (other == d || copy || (!is_virtual(d) && !is_virtual(other))) return;
                    if (location(d) == location(other)) {
                        problem = "block " + std::to_string(b) + " instruction " + std::to_string(i) +
                                  ": registers " + std::to_string(d) + " and " + std::to_string(other) + " collide";
                    }
                });
            });
            if (!problem.empty()) return problem;
            for_each_def(in, [&](MReg d) { live.erase(d); });
            for_each_use(in, [&](MReg u) { live.insert(u); });
        }
    }
    return {};
}

class RegisterAllocation : public testing::TestWithParam<opt::Level> {};

TEST_P(RegisterAllocation, NeverSharesALocationBetweenLiveValues) {
    for (const std::string& source : {std::string(kPressure), std::string(kKitchenSink)}) {
        const MModule module = select(source, GetParam());
        for (const MFunction& fn : module.functions) {
            EXPECT_EQ(conflicts(fn, linear_scan(fn)), "") << "linear scan, " << fn.name;
            EXPECT_EQ(conflicts(fn, graph_coloring(fn)), "") << "graph colouring, " << fn.name;
        }
    }
}

TEST_P(RegisterAllocation, LeavesNoVirtualRegisters) {
    for (const Allocator allocator : {Allocator::LinearScan, Allocator::GraphColoring}) {
        MModule module = select(kPressure, GetParam());
        for (MFunction& fn : module.functions) {
            const AllocationStats stats = allocate_registers(fn, allocator);
            for (const MBlock& block : fn.blocks) {
                for (const MInst& in : block.instrs) {
                    for (const MOperand& op : in.ops) {
                        EXPECT_FALSE(op.is_reg() && is_virtual(op.reg));
                    }
                }
            }
            if (fn.name == "main") {
                EXPECT_GT(stats.spilled, 0) << "the program should not fit in registers";
            }
        }
    }
}

INSTANTIATE_TEST_SUITE_P(Levels, RegisterAllocation,
                         testing::Values(opt::Level::O0, opt::Level::O1, opt::Level::O2));

}  // namespace
