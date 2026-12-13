#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "forge/ast/ast.hpp"
#include "forge/backend/codegen.hpp"
#include "forge/optimizer/pass_manager.hpp"
#include "forge/support/diagnostics.hpp"

namespace forge {

/// Lexes, parses and type checks. Empty when `diagnostics` has errors.
[[nodiscard]] std::optional<ast::Program> run_frontend(const SourceFile& file, DiagnosticEngine& diagnostics);

/// Lowers a checked program and optimizes it. The observer, if any, sees each
/// pass that changed a function.
[[nodiscard]] ir::Module build_ir(const ast::Program& program, opt::Level level,
                                  opt::PassManager::Observer observer = {});

/// Assembles `assembly` and links it with the runtime using the system `cc`.
/// Returns an error message on failure.
[[nodiscard]] std::optional<std::string> link_executable(const std::string& assembly,
                                                         const std::filesystem::path& output,
                                                         const std::filesystem::path& runtime);

/// Runs a program and waits. Returns its exit status, 128 + N if signal N killed
/// it, or -1 if it could not be started.
[[nodiscard]] int run_program(const std::vector<std::string>& argv);

/// The runtime library: $FORGE_RUNTIME, or next to the running executable.
[[nodiscard]] std::filesystem::path find_runtime();

}  // namespace forge
