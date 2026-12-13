#include "forge/driver/compiler.hpp"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <system_error>

#include "forge/ir/irgen.hpp"
#include "forge/lexer/lexer.hpp"
#include "forge/parser/parser.hpp"
#include "forge/semantic/analyzer.hpp"

extern char** environ;

namespace forge {

std::optional<ast::Program> run_frontend(const SourceFile& file, DiagnosticEngine& diagnostics) {
    const std::vector<Token> tokens = lex(file, diagnostics);
    ast::Program program = parse(tokens, file, diagnostics);
    // Type checking a partial tree would only produce follow-on errors.
    if (diagnostics.has_errors()) return std::nullopt;
    if (!analyze(program, diagnostics)) return std::nullopt;
    return program;
}

ir::Module build_ir(const ast::Program& program, opt::Level level, opt::PassManager::Observer observer) {
    ir::Module module = ir::lower(program);
    opt::PassManager passes = opt::PassManager::for_level(level);
    passes.set_observer(std::move(observer));
    passes.run(module);
    return module;
}

int run_program(const std::vector<std::string>& argv) {
    std::vector<char*> raw;
    raw.reserve(argv.size() + 1);
    for (const std::string& arg : argv) raw.push_back(const_cast<char*>(arg.c_str()));
    raw.push_back(nullptr);

    // No shell is involved, so paths need no quoting.
    pid_t child = 0;
    if (posix_spawnp(&child, raw[0], nullptr, nullptr, raw.data(), environ) != 0) return -1;
    int status = 0;
    if (waitpid(child, &status, 0) != child) return -1;
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::optional<std::string> link_executable(const std::string& assembly, const std::filesystem::path& output,
                                           const std::filesystem::path& runtime) {
    if (!std::filesystem::exists(runtime)) {
        return "runtime library not found at " + runtime.string() + " (set FORGE_RUNTIME)";
    }
    std::string path = (std::filesystem::temp_directory_path() / "forge-XXXXXX.s").string();
    const int fd = mkstemps(path.data(), 2);
    if (fd < 0) return "cannot create a temporary file";

    std::size_t written = 0;
    while (written < assembly.size()) {
        const ssize_t n = write(fd, assembly.data() + written, assembly.size() - written);
        if (n <= 0) break;
        written += static_cast<std::size_t>(n);
    }
    close(fd);

    std::optional<std::string> error;
    if (written != assembly.size()) {
        error = "cannot write the assembly file";
    } else {
        const int status = run_program({"cc", "-o", output.string(), path, runtime.string()});
        if (status == -1) error = "cannot run `cc`; a C toolchain is needed to assemble and link";
        if (status > 0) error = "`cc` failed with status " + std::to_string(status);
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return error;
}

std::filesystem::path find_runtime() {
    if (const char* configured = std::getenv("FORGE_RUNTIME")) return configured;
    std::error_code error;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", error);
    const auto directory = error ? std::filesystem::path(".") : self.parent_path();
    const auto beside = directory / "libforgert.a";
    if (std::filesystem::exists(beside)) return beside;
    return directory / ".." / "lib" / "forge" / "libforgert.a";
}

}  // namespace forge
