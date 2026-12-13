#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace forge {

/// Half-open byte range [begin, end) into a source file.
struct SourceSpan {
    std::uint32_t begin = 0;
    std::uint32_t end = 0;

    /// Smallest span covering both operands.
    [[nodiscard]] static SourceSpan join(SourceSpan a, SourceSpan b) {
        return {a.begin < b.begin ? a.begin : b.begin, a.end > b.end ? a.end : b.end};
    }
};

/// One-based line and column. Columns count bytes.
struct LineColumn {
    std::uint32_t line = 1;
    std::uint32_t column = 1;
};

class SourceFile {
public:
    SourceFile(std::string name, std::string text);

    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] std::string_view text() const { return text_; }
    [[nodiscard]] std::string_view slice(SourceSpan span) const;
    [[nodiscard]] LineColumn locate(std::uint32_t offset) const;
    /// Text of a one-based line, without its newline.
    [[nodiscard]] std::string_view line(std::uint32_t number) const;

private:
    std::string name_;
    std::string text_;
    std::vector<std::uint32_t> line_starts_;
};

}  // namespace forge
