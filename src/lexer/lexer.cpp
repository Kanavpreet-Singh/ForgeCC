#include "forge/lexer/lexer.hpp"

#include <charconv>
#include <string>
#include <utility>

namespace forge {
namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_ident_start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_ident_char(char c) { return is_ident_start(c) || is_digit(c); }

class Lexer {
public:
    Lexer(const SourceFile& file, DiagnosticEngine& diagnostics) : text_(file.text()), diagnostics_(diagnostics) {}

    std::vector<Token> run() {
        while (true) {
            skip_trivia();
            if (at_end()) break;
            next_token();
        }
        push(TokenKind::EndOfFile, pos_);
        return std::move(tokens_);
    }

private:
    [[nodiscard]] bool at_end() const { return pos_ >= text_.size(); }
    [[nodiscard]] char peek(std::size_t ahead = 0) const {
        return pos_ + ahead < text_.size() ? text_[pos_ + ahead] : '\0';
    }
    bool match(char expected) {
        if (peek() != expected) return false;
        ++pos_;
        return true;
    }
    [[nodiscard]] SourceSpan span_from(std::size_t start) const {
        return {static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(pos_)};
    }
    Token& push(TokenKind kind, std::size_t start) {
        tokens_.push_back({kind, span_from(start), text_.substr(start, pos_ - start)});
        return tokens_.back();
    }

    void skip_trivia() {
        while (!at_end()) {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else if (c == '/' && peek(1) == '/') {
                while (!at_end() && peek() != '\n') ++pos_;
            } else if (c == '/' && peek(1) == '*') {
                const std::size_t start = pos_;
                const std::size_t close = text_.find("*/", pos_ + 2);
                if (close == std::string_view::npos) {
                    pos_ = start + 2;
                    diagnostics_.error("E0002", span_from(start), "unterminated block comment")
                        .with_label("comment starts here");
                    pos_ = text_.size();
                } else {
                    pos_ = close + 2;
                }
            } else {
                return;
            }
        }
    }

    void next_token() {
        const std::size_t start = pos_;
        const char c = text_[pos_++];
        if (is_ident_start(c)) return identifier(start);
        if (is_digit(c)) return number(start);

        using K = TokenKind;
        const auto one = [&](K kind) { push(kind, start); };
        const auto with_equals = [&](K plain, K compound) { push(match('=') ? compound : plain, start); };
        switch (c) {
            case '(': return one(K::LParen);
            case ')': return one(K::RParen);
            case '{': return one(K::LBrace);
            case '}': return one(K::RBrace);
            case '[': return one(K::LBracket);
            case ']': return one(K::RBracket);
            case ',': return one(K::Comma);
            case ':': return one(K::Colon);
            case ';': return one(K::Semicolon);
            case '^': return one(K::Caret);
            case '+': return with_equals(K::Plus, K::PlusAssign);
            case '*': return with_equals(K::Star, K::StarAssign);
            case '/': return with_equals(K::Slash, K::SlashAssign);
            case '%': return with_equals(K::Percent, K::PercentAssign);
            case '=': return with_equals(K::Assign, K::EqualEqual);
            case '!': return with_equals(K::Bang, K::BangEqual);
            case '-': return one(match('>') ? K::Arrow : match('=') ? K::MinusAssign : K::Minus);
            case '<': return one(match('<') ? K::Shl : match('=') ? K::LessEqual : K::Less);
            case '>': return one(match('>') ? K::Shr : match('=') ? K::GreaterEqual : K::Greater);
            case '&': return one(match('&') ? K::AmpAmp : K::Amp);
            case '|': return one(match('|') ? K::PipePipe : K::Pipe);
            case '.':
                if (match('.')) return one(K::DotDot);
                break;
            default: break;
        }
        // Consume a whole UTF-8 sequence so one character yields one error.
        while (!at_end() && (static_cast<unsigned char>(peek()) & 0xC0) == 0x80) ++pos_;
        diagnostics_.error("E0001", span_from(start),
                           "unexpected character `" + std::string(text_.substr(start, pos_ - start)) + "`");
    }

    void identifier(std::size_t start) {
        while (is_ident_char(peek())) ++pos_;
        const std::string_view word = text_.substr(start, pos_ - start);
        static constexpr std::pair<std::string_view, TokenKind> keywords[] = {
            {"fn", TokenKind::KwFn},         {"let", TokenKind::KwLet},       {"mut", TokenKind::KwMut},
            {"if", TokenKind::KwIf},         {"else", TokenKind::KwElse},     {"while", TokenKind::KwWhile},
            {"for", TokenKind::KwFor},       {"in", TokenKind::KwIn},         {"return", TokenKind::KwReturn},
            {"break", TokenKind::KwBreak},   {"continue", TokenKind::KwContinue},
            {"true", TokenKind::KwTrue},     {"false", TokenKind::KwFalse},   {"as", TokenKind::KwAs},
        };
        for (const auto& [name, kind] : keywords) {
            if (word == name) {
                push(kind, start);
                return;
            }
        }
        push(TokenKind::Identifier, start);
    }

    void digits() {
        while (is_digit(peek()) || peek() == '_') ++pos_;
    }

    void number(std::size_t start) {
        digits();
        bool is_float = false;
        // "1..5" is a range, so a dot only continues the number when a digit follows.
        if (peek() == '.' && is_digit(peek(1))) {
            is_float = true;
            ++pos_;
            digits();
        }
        if ((peek() == 'e' || peek() == 'E') &&
            (is_digit(peek(1)) || ((peek(1) == '+' || peek(1) == '-') && is_digit(peek(2))))) {
            is_float = true;
            pos_ += 2;
            digits();
        }
        if (is_ident_char(peek())) {
            while (is_ident_char(peek())) ++pos_;
            diagnostics_.error("E0003", span_from(start), "invalid number literal");
            push(TokenKind::IntLiteral, start);
            return;
        }

        std::string cleaned;
        for (const char c : text_.substr(start, pos_ - start)) {
            if (c != '_') cleaned += c;
        }
        const char* first = cleaned.data();
        const char* last = first + cleaned.size();
        if (is_float) {
            Token& token = push(TokenKind::FloatLiteral, start);
            if (std::from_chars(first, last, token.float_value).ec != std::errc{}) {
                diagnostics_.error("E0004", token.span, "float literal is out of range");
            }
        } else {
            Token& token = push(TokenKind::IntLiteral, start);
            if (std::from_chars(first, last, token.int_value).ec != std::errc{}) {
                diagnostics_.error("E0004", token.span, "integer literal is out of range");
            }
        }
    }

    std::string_view text_;
    DiagnosticEngine& diagnostics_;
    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
};

}  // namespace

std::vector<Token> lex(const SourceFile& file, DiagnosticEngine& diagnostics) {
    return Lexer(file, diagnostics).run();
}

}  // namespace forge
