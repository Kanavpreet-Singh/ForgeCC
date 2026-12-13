#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "forge/support/source.hpp"

namespace forge {

enum class Severity { Error, Warning };

struct Diagnostic {
    Severity severity = Severity::Error;
    std::string code;     ///< Stable identifier such as "E0021".
    std::string message;  ///< Headline.
    SourceSpan span;
    std::string label;  ///< Text printed next to the carets; may be empty.
    std::string help;   ///< Suggested fix; may be empty.

    Diagnostic& with_label(std::string text) {
        label = std::move(text);
        return *this;
    }
    Diagnostic& with_help(std::string text) {
        help = std::move(text);
        return *this;
    }
};

/// Collects diagnostics from every compiler stage.
class DiagnosticEngine {
public:
    Diagnostic& error(std::string code, SourceSpan span, std::string message);
    Diagnostic& warning(std::string code, SourceSpan span, std::string message);

    [[nodiscard]] bool has_errors() const { return error_count_ > 0; }
    [[nodiscard]] std::size_t error_count() const { return error_count_; }
    [[nodiscard]] const std::vector<Diagnostic>& all() const { return diagnostics_; }

    [[nodiscard]] std::string render(const SourceFile& file, const Diagnostic& diagnostic) const;
    [[nodiscard]] std::string render_all(const SourceFile& file) const;

private:
    std::vector<Diagnostic> diagnostics_;
    std::size_t error_count_ = 0;
};

}  // namespace forge
