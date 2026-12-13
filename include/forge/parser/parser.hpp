#pragma once

#include <vector>

#include "forge/ast/ast.hpp"
#include "forge/lexer/token.hpp"
#include "forge/support/diagnostics.hpp"

namespace forge {

/// Builds an AST from `tokens`, which must end with EndOfFile. After a syntax
/// error the parser resumes at the next statement, so the returned tree may be
/// partial. Callers must check `diagnostics` before using it.
[[nodiscard]] ast::Program parse(const std::vector<Token>& tokens, const SourceFile& file,
                                 DiagnosticEngine& diagnostics);

}  // namespace forge
