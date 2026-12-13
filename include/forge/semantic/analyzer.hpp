#pragma once

#include "forge/ast/ast.hpp"
#include "forge/support/diagnostics.hpp"

namespace forge {

/// Resolves names and checks types. On success every expression has a type,
/// every name has a LocalId and each function lists its locals. Returns false
/// when errors were reported.
bool analyze(ast::Program& program, DiagnosticEngine& diagnostics);

}  // namespace forge
