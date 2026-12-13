#include "forge/lexer/token.hpp"

namespace forge {

std::string_view describe(TokenKind kind) {
    switch (kind) {
        case TokenKind::EndOfFile: return "end of file";
        case TokenKind::Identifier: return "identifier";
        case TokenKind::IntLiteral: return "integer literal";
        case TokenKind::FloatLiteral: return "float literal";
        case TokenKind::KwFn: return "`fn`";
        case TokenKind::KwLet: return "`let`";
        case TokenKind::KwMut: return "`mut`";
        case TokenKind::KwIf: return "`if`";
        case TokenKind::KwElse: return "`else`";
        case TokenKind::KwWhile: return "`while`";
        case TokenKind::KwFor: return "`for`";
        case TokenKind::KwIn: return "`in`";
        case TokenKind::KwReturn: return "`return`";
        case TokenKind::KwBreak: return "`break`";
        case TokenKind::KwContinue: return "`continue`";
        case TokenKind::KwTrue: return "`true`";
        case TokenKind::KwFalse: return "`false`";
        case TokenKind::KwAs: return "`as`";
        case TokenKind::LParen: return "`(`";
        case TokenKind::RParen: return "`)`";
        case TokenKind::LBrace: return "`{`";
        case TokenKind::RBrace: return "`}`";
        case TokenKind::LBracket: return "`[`";
        case TokenKind::RBracket: return "`]`";
        case TokenKind::Comma: return "`,`";
        case TokenKind::Colon: return "`:`";
        case TokenKind::Semicolon: return "`;`";
        case TokenKind::Arrow: return "`->`";
        case TokenKind::DotDot: return "`..`";
        case TokenKind::Plus: return "`+`";
        case TokenKind::Minus: return "`-`";
        case TokenKind::Star: return "`*`";
        case TokenKind::Slash: return "`/`";
        case TokenKind::Percent: return "`%`";
        case TokenKind::Assign: return "`=`";
        case TokenKind::PlusAssign: return "`+=`";
        case TokenKind::MinusAssign: return "`-=`";
        case TokenKind::StarAssign: return "`*=`";
        case TokenKind::SlashAssign: return "`/=`";
        case TokenKind::PercentAssign: return "`%=`";
        case TokenKind::EqualEqual: return "`==`";
        case TokenKind::BangEqual: return "`!=`";
        case TokenKind::Less: return "`<`";
        case TokenKind::LessEqual: return "`<=`";
        case TokenKind::Greater: return "`>`";
        case TokenKind::GreaterEqual: return "`>=`";
        case TokenKind::Shl: return "`<<`";
        case TokenKind::Shr: return "`>>`";
        case TokenKind::AmpAmp: return "`&&`";
        case TokenKind::PipePipe: return "`||`";
        case TokenKind::Amp: return "`&`";
        case TokenKind::Pipe: return "`|`";
        case TokenKind::Caret: return "`^`";
        case TokenKind::Bang: return "`!`";
    }
    return "token";
}

}  // namespace forge
