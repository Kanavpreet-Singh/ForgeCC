#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include "forge/driver/compiler.hpp"
#include "forge/ir/verifier.hpp"

namespace {

namespace fs = std::filesystem;

constexpr const char* kVersion = "forge " FORGE_VERSION;

constexpr const char* kUsage = R"(Usage: forge <command> <file.fg> [options]

Commands:
  compile     build a native executable
  run         build and execute, exiting with the program's status
  check       report errors without generating code
  emit-ir     print the intermediate representation
  emit-asm    print the x86-64 assembly

Options:
  -o <path>            output file
  -O0 | -O1 | -O2      optimization level (default -O0)
  --regalloc=<name>    linear (default) or graph
  --dump-ast           print the syntax tree
  --dump-ir            print the IR that is handed to the backend
  --dump-cfg           print control flow graphs in Graphviz format
  --print-after-all    print the IR after every pass that changes it
  --stats              report instruction and spill counts on stderr
  -h, --help           show this help
  --version            show the version

Exit status: 0 success, 1 errors in the program, 2 bad usage, 3 toolchain failure.
)";

enum ExitCode { kOk = 0, kProgramError = 1, kUsageError = 2, kInternalError = 3 };

struct Options {
    std::string command;
    std::string input;
    std::string output;
    forge::opt::Level level = forge::opt::Level::O0;
    forge::x86::Allocator allocator = forge::x86::Allocator::LinearScan;
    bool dump_ast = false;
    bool dump_ir = false;
    bool dump_cfg = false;
    bool print_after_all = false;
    bool stats = false;
};

int usage_error(const std::string& message) {
    std::cerr << "forge: " << message << "\nTry `forge --help`.\n";
    return kUsageError;
}

/// Returns an exit code when parsing ends the program.
std::optional<int> parse_arguments(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            std::cout << kUsage;
            return kOk;
        }
        if (arg == "--version") {
            std::cout << kVersion << "\n";
            return kOk;
        }
        if (arg == "-o") {
            if (++i == argc) return usage_error("`-o` needs a path");
            options.output = argv[i];
        } else if (arg == "-O0") {
            options.level = forge::opt::Level::O0;
        } else if (arg == "-O1") {
            options.level = forge::opt::Level::O1;
        } else if (arg == "-O2") {
            options.level = forge::opt::Level::O2;
        } else if (arg == "--regalloc=linear") {
            options.allocator = forge::x86::Allocator::LinearScan;
        } else if (arg == "--regalloc=graph") {
            options.allocator = forge::x86::Allocator::GraphColoring;
        } else if (arg == "--dump-ast") {
            options.dump_ast = true;
        } else if (arg == "--dump-ir") {
            options.dump_ir = true;
        } else if (arg == "--dump-cfg") {
            options.dump_cfg = true;
        } else if (arg == "--print-after-all") {
            options.print_after_all = true;
        } else if (arg == "--stats") {
            options.stats = true;
        } else if (arg.size() > 1 && arg[0] == '-') {
            return usage_error("unknown option `" + arg + "`");
        } else if (options.command.empty()) {
            options.command = arg;
        } else if (options.input.empty()) {
            options.input = arg;
        } else {
            return usage_error("unexpected argument `" + arg + "`");
        }
    }
    if (options.command.empty()) return usage_error("no command given");
    const auto& c = options.command;
    if (c != "compile" && c != "run" && c != "check" && c != "emit-ir" && c != "emit-asm") {
        return usage_error("unknown command `" + c + "`");
    }
    if (options.input.empty()) return usage_error("no input file");
    return std::nullopt;
}

bool write_text(const std::string& path, const std::string& text) {
    if (path.empty()) {
        std::cout << text;
        return true;
    }
    std::ofstream out(path, std::ios::binary);
    out << text;
    return static_cast<bool>(out.flush());
}

void print_stats(const forge::x86::CodegenStats& stats) {
    std::cerr << "instructions:      " << stats.instructions << "\n"
              << "virtual registers: " << stats.allocation.virtual_registers << "\n"
              << "spilled:           " << stats.allocation.spilled << "\n"
              << "spill loads:       " << stats.allocation.reloads << "\n"
              << "spill stores:      " << stats.allocation.spill_stores << "\n";
}

int execute(const Options& options) {
    std::error_code error;
    if (!fs::is_regular_file(options.input, error)) {
        std::cerr << "forge: cannot read `" << options.input << "`\n";
        return kUsageError;
    }
    std::ifstream stream(options.input, std::ios::binary);
    std::ostringstream text;
    text << stream.rdbuf();
    if (!stream) {
        std::cerr << "forge: cannot read `" << options.input << "`\n";
        return kUsageError;
    }

    const forge::SourceFile file(options.input, text.str());
    forge::DiagnosticEngine diagnostics;
    const auto program = forge::run_frontend(file, diagnostics);
    std::cerr << diagnostics.render_all(file);
    if (!program) {
        const auto count = diagnostics.error_count();
        std::cerr << "forge: " << count << (count == 1 ? " error\n" : " errors\n");
        return kProgramError;
    }
    if (options.dump_ast) std::cout << forge::ast::dump(*program);
    if (options.command == "check") return kOk;

    forge::opt::PassManager::Observer observer;
    if (options.print_after_all) {
        observer = [](const std::string& pass, const forge::ir::Function& fn) {
            std::cout << "; after " << pass << "\n" << forge::ir::to_string(fn) << "\n";
        };
    }
    const forge::ir::Module module = forge::build_ir(*program, options.level, observer);
    if (const auto problems = forge::ir::verify(module); !problems.empty()) {
        std::cerr << "forge: internal error, invalid IR:\n";
        for (const auto& problem : problems) std::cerr << "  " << problem << "\n";
        return kInternalError;
    }
    if (options.dump_cfg) std::cout << forge::ir::to_dot(module);
    if (options.command == "emit-ir") {
        return write_text(options.output, forge::ir::to_string(module)) ? kOk : kInternalError;
    }
    if (options.dump_ir) std::cout << forge::ir::to_string(module);

    const forge::x86::CodegenResult code = forge::x86::generate(module, options.allocator);
    if (options.stats) print_stats(code.stats);
    if (options.command == "emit-asm") {
        return write_text(options.output, code.assembly) ? kOk : kInternalError;
    }

    fs::path output = options.output;
    fs::path temporary;
    if (options.command == "run") {
        std::string pattern = (fs::temp_directory_path() / "forge-run-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) {
            std::cerr << "forge: cannot create a temporary directory\n";
            return kInternalError;
        }
        temporary = pattern;
        output = temporary / "program";
    } else if (output.empty()) {
        output = fs::path(options.input).stem();
        if (output == fs::path(options.input).filename()) output += ".out";
    }
    if (fs::exists(output, error) && fs::equivalent(output, options.input, error)) {
        std::cerr << "forge: refusing to overwrite the input file\n";
        return kUsageError;
    }

    int status = kOk;
    if (const auto failure = forge::link_executable(code.assembly, output, forge::find_runtime())) {
        std::cerr << "forge: " << *failure << "\n";
        status = kInternalError;
    } else if (options.command == "run") {
        std::cout.flush();
        status = forge::run_program({output.string()});
        if (status < 0) status = kInternalError;
    }
    if (!temporary.empty()) fs::remove_all(temporary, error);
    return status;
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (const auto code = parse_arguments(argc, argv, options)) return *code;
    try {
        return execute(options);
    } catch (const std::exception& error) {
        std::cerr << "forge: internal error: " << error.what() << "\n";
        return kInternalError;
    }
}
