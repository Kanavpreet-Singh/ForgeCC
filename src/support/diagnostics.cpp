#include "forge/support/diagnostics.hpp"

#include <algorithm>

namespace forge {

Diagnostic& DiagnosticEngine::error(std::string code, SourceSpan span, std::string message) {
    ++error_count_;
    diagnostics_.push_back({Severity::Error, std::move(code), std::move(message), span, {}, {}});
    return diagnostics_.back();
}

Diagnostic& DiagnosticEngine::warning(std::string code, SourceSpan span, std::string message) {
    diagnostics_.push_back({Severity::Warning, std::move(code), std::move(message), span, {}, {}});
    return diagnostics_.back();
}

std::string DiagnosticEngine::render(const SourceFile& file, const Diagnostic& d) const {
    const LineColumn at = file.locate(d.span.begin);
    const std::string_view source_line = file.line(at.line);
    const std::string number = std::to_string(at.line);
    const std::string gutter(number.size() + 1, ' ');

    std::string out = d.severity == Severity::Error ? "error" : "warning";
    out += "[" + d.code + "]: " + d.message + "\n";
    out += gutter + "--> " + file.name() + ":" + number + ":" + std::to_string(at.column) + "\n";
    out += gutter + "|\n";
    out += number + " | " + std::string(source_line) + "\n";

    // Tabs are copied into the marker line so the carets stay aligned.
    std::string marker;
    for (std::uint32_t i = 0; i + 1 < at.column && i < source_line.size(); ++i) {
        marker += source_line[i] == '\t' ? '\t' : ' ';
    }
    const std::size_t remaining = source_line.size() >= at.column ? source_line.size() - at.column + 1 : 1;
    const std::size_t width = std::clamp<std::size_t>(d.span.end - d.span.begin, 1, std::max<std::size_t>(remaining, 1));
    marker += std::string(width, '^');
    if (!d.label.empty()) marker += " " + d.label;
    out += gutter + "| " + marker + "\n";

    if (!d.help.empty()) out += "\nhelp: " + d.help + "\n";
    return out;
}

std::string DiagnosticEngine::render_all(const SourceFile& file) const {
    std::string out;
    for (const Diagnostic& d : diagnostics_) {
        out += render(file, d);
        out += '\n';
    }
    return out;
}

}  // namespace forge
