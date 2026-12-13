// End to end: compile real programs, run them and compare what they print.
#include <algorithm>
#include <gtest/gtest.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

namespace {

namespace fs = std::filesystem;

struct Outcome {
    int status = -1;
    std::string out;
};

Outcome shell(const std::string& command) {
    Outcome result;
    FILE* pipe = popen(command.c_str(), "r");
    if (pipe == nullptr) return result;
    char buffer[4096];
    std::size_t n = 0;
    while ((n = fread(buffer, 1, sizeof buffer, pipe)) > 0) result.out.append(buffer, n);
    const int status = pclose(pipe);
    result.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return result;
}

std::string read_file(const fs::path& path, const std::string& fallback = {}) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return fallback;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

fs::path scratch_directory() {
    static const fs::path directory = [] {
        const fs::path p = fs::temp_directory_path() / ("forge-e2e-" + std::to_string(getpid()));
        fs::create_directories(p);
        return p;
    }();
    return directory;
}

const std::vector<std::string> kConfigurations = {
    "-O0 --regalloc=linear", "-O0 --regalloc=graph",  "-O1 --regalloc=linear",
    "-O1 --regalloc=graph",  "-O2 --regalloc=linear", "-O2 --regalloc=graph",
};

/// Compiles `source` and runs the result. Compile failures are test failures.
Outcome compile_and_run(const fs::path& source, const std::string& flags) {
    const fs::path binary = scratch_directory() / "program";
    fs::remove(binary);
    const Outcome build =
        shell(std::string(FORGE_BINARY) + " compile " + source.string() + " " + flags + " -o " + binary.string() +
              " 2>&1");
    EXPECT_EQ(build.status, 0) << source << " " << flags << "\n" << build.out;
    if (build.status != 0) return {};
    // The runtime reports traps on stderr, which is not part of the output.
    return shell(binary.string() + " 2>/dev/null");
}

std::vector<fs::path> programs(const char* directory) {
    std::vector<fs::path> result;
    for (const auto& entry : fs::directory_iterator(fs::path(FORGE_TEST_DIR) / directory)) {
        if (entry.path().extension() == ".fg") result.push_back(entry.path());
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::string test_name(const testing::TestParamInfo<fs::path>& info) { return info.param.stem().string(); }

class Program : public testing::TestWithParam<fs::path> {};
class InvalidProgram : public testing::TestWithParam<fs::path> {};

TEST_P(Program, BehavesTheSameAtEveryOptimizationLevel) {
    fs::path expected = GetParam();
    const std::string out = read_file(expected.replace_extension(".out"));
    const int status = std::stoi(read_file(expected.replace_extension(".status"), "0"));
    for (const std::string& flags : kConfigurations) {
        const Outcome got = compile_and_run(GetParam(), flags);
        EXPECT_EQ(got.out, out) << flags;
        EXPECT_EQ(got.status, status) << flags;
    }
}

/// The file name starts with the diagnostic code the program must trigger.
TEST_P(InvalidProgram, IsRejectedWithItsCode) {
    const std::string name = GetParam().filename().string();
    const std::string code = name.substr(0, name.find('_'));
    const Outcome got = shell(std::string(FORGE_BINARY) + " check " + GetParam().string() + " 2>&1");
    EXPECT_EQ(got.status, 1) << got.out;
    EXPECT_NE(got.out.find("error[" + code + "]"), std::string::npos) << got.out;
}

INSTANTIATE_TEST_SUITE_P(Corpus, Program, testing::ValuesIn(programs("programs")), test_name);
INSTANTIATE_TEST_SUITE_P(Corpus, InvalidProgram, testing::ValuesIn(programs("invalid")), test_name);

// ---- differential testing --------------------------------------------------

/// Writes random but valid programs: integer and float arithmetic, branches,
/// loops, arrays and calls. Unoptimized output is the reference.
class Generator {
public:
    explicit Generator(unsigned seed) : random_(seed) {}

    std::string program() {
        std::string out = "fn mix(a: i64, b: i64, c: i64) -> i64 { (a ^ (b << 1)) + c * 3 }\n";
        out += "fn main() -> i64 {\n";
        for (int i = 0; i < kInts; ++i) out += "  let mut v" + num(i) + " = " + constant() + ";\n";
        for (int i = 0; i < kFloats; ++i) out += "  let mut f" + num(i) + " = " + num(pick(50)) + ".25;\n";
        out += "  let mut arr = [1, 2, 3, 4, 5, 6, 7, 8];\n";
        const int statements = 6 + pick(10);
        for (int i = 0; i < statements; ++i) out += statement(2);
        for (int i = 0; i < kInts; ++i) out += "  print(v" + num(i) + ");\n";
        for (int i = 0; i < kFloats; ++i) out += "  print(f" + num(i) + ");\n";
        out += "  for i in 0..8 { print(arr[i]); }\n  0\n}\n";
        return out;
    }

private:
    static constexpr int kInts = 8;
    static constexpr int kFloats = 3;

    int pick(int bound) { return static_cast<int>(random_() % static_cast<unsigned>(bound)); }
    static std::string num(int v) { return std::to_string(v); }
    std::string constant() {
        switch (pick(5)) {
            case 0: return "0";
            case 1: return "1";
            case 2: return "-" + num(pick(100));
            case 3: return num(1 << pick(20));
            default: return num(pick(1000));
        }
    }
    std::string variable() { return "v" + num(pick(kInts)); }

    std::string integer(int depth) {
        if (depth <= 0 || pick(3) == 0) return pick(3) == 0 ? constant() : variable();
        static const char* const operators[] = {"+", "-", "*", "&", "|", "^", "<<", ">>"};
        switch (pick(14)) {
            case 0:  // A divisor that is never 0 or -1.
                return "(" + integer(depth - 1) + " / ((" + integer(depth - 1) + " & 15) + 1))";
            case 1: return "(" + integer(depth - 1) + " % ((" + integer(depth - 1) + " & 15) + 1))";
            case 2: return "(if " + boolean(depth - 1) + " { " + integer(depth - 1) + " } else { " +
                           integer(depth - 1) + " })";
            case 3: return "mix(" + integer(depth - 1) + ", " + integer(depth - 1) + ", " + integer(depth - 1) + ")";
            case 4: return "arr[" + integer(depth - 1) + " & 7]";
            case 5: return "(-" + integer(depth - 1) + ")";
            case 6: return "(" + floating(depth - 1) + " as i64)";
            case 7: return "(" + integer(depth - 1) + " / " + num(1 << pick(12)) + ")";
            case 8: return "(" + integer(depth - 1) + " % " + num(1 << pick(12)) + ")";
            default:
                return "(" + integer(depth - 1) + " " + operators[pick(8)] + " " + integer(depth - 1) + ")";
        }
    }

    std::string floating(int depth) {
        if (depth <= 0 || pick(3) == 0) return pick(3) == 0 ? num(pick(10)) + ".5" : "f" + num(pick(kFloats));
        static const char* const operators[] = {"+", "-", "*", "/"};
        if (pick(6) == 0) return "(" + integer(depth - 1) + " as f64)";
        return "(" + floating(depth - 1) + " " + operators[pick(4)] + " " + floating(depth - 1) + ")";
    }

    std::string boolean(int depth) {
        static const char* const comparisons[] = {"==", "!=", "<", "<=", ">", ">="};
        const std::string op = comparisons[pick(6)];
        if (depth <= 0) return "(" + variable() + " " + op + " " + constant() + ")";
        switch (pick(5)) {
            case 0: return "(" + boolean(depth - 1) + " && " + boolean(depth - 1) + ")";
            case 1: return "(" + boolean(depth - 1) + " || !" + boolean(depth - 1) + ")";
            case 2: return "(" + floating(depth - 1) + " " + op + " " + floating(depth - 1) + ")";
            default: return "(" + integer(depth - 1) + " " + op + " " + integer(depth - 1) + ")";
        }
    }

    std::string statement(int depth) {
        switch (depth > 0 ? pick(7) : pick(3)) {
            case 0: return "  " + variable() + " = " + integer(3) + ";\n";
            case 1: return "  arr[" + integer(2) + " & 7] += " + integer(2) + ";\n";
            case 2: return "  f" + num(pick(kFloats)) + " = " + floating(3) + ";\n";
            case 3:
                return "  if " + boolean(2) + " {\n" + statement(depth - 1) + "  } else {\n" + statement(depth - 1) +
                       "  }\n";
            case 4: {
                const std::string i = "i" + num(loops_++);
                return "  for " + i + " in 0.." + num(1 + pick(6)) + " {\n" + statement(depth - 1) + "  " +
                       variable() + " += " + i + ";\n" + statement(depth - 1) + "  }\n";
            }
            case 5: return "  print(" + integer(3) + ");\n";
            default: {
                // Swapping in a loop produces cyclic phi copies.
                const std::string a = variable();
                const std::string b = variable();
                const std::string t = "t" + num(loops_++);
                return "  for " + t + " in 0..3 { let s" + t + " = " + a + "; " +
                       (a == b ? "" : a + " = " + b + "; " + b + " = s" + t + "; ") + "}\n";
            }
        }
    }

    std::mt19937 random_;
    int loops_ = 0;
};

TEST(Differential, RandomProgramsMatchUnoptimizedOutput) {
    // FORGE_FUZZ_SEEDS raises the count for longer local runs.
    const char* configured = std::getenv("FORGE_FUZZ_SEEDS");
    const unsigned kPrograms = configured ? static_cast<unsigned>(std::stoul(configured)) : 60;
    const fs::path source = scratch_directory() / "random.fg";
    for (unsigned seed = 1; seed <= kPrograms; ++seed) {
        std::ofstream(source) << Generator(seed).program();
        const Outcome reference = compile_and_run(source, kConfigurations.front());
        ASSERT_EQ(reference.status, 0) << "seed " << seed << "\n" << read_file(source);
        for (std::size_t i = 1; i < kConfigurations.size(); ++i) {
            const Outcome got = compile_and_run(source, kConfigurations[i]);
            ASSERT_EQ(got.out, reference.out)
                << "seed " << seed << " " << kConfigurations[i] << "\n" << read_file(source);
        }
    }
}

}  // namespace
