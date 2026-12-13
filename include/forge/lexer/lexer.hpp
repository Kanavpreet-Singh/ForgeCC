#pragma once

#include <vector>

#include "forge/lexer/token.hpp"
#include "forge/support/diagnostics.hpp"

namespace forge {

/// Splits source text into tokens. Errors are reported and lexing continues,
/// so one run can report several problems. The result always ends with EndOfFile.
[[nodiscard]] std::vector<Token> lex(const SourceFile& file, DiagnosticEngine& diagnostics);

}  // namespace forge
