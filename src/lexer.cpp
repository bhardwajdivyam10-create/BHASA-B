#include "bhasa/lexer.hpp"

#include <unordered_map>

namespace bhasa {

namespace {

const std::unordered_map<std::string, TokenKind> keywords = {
    {"module", TokenKind::Module}, {"use", TokenKind::Use},
    {"bind", TokenKind::Bind}, {"fixed", TokenKind::Fixed},
    {"deed", TokenKind::Deed}, {"yield", TokenKind::Yield},
    {"when", TokenKind::When}, {"otherwise", TokenKind::Otherwise},
    {"else", TokenKind::Else}, {"repeat", TokenKind::Repeat},
    {"while", TokenKind::While}, {"for", TokenKind::For}, {"in", TokenKind::In},
    {"return", TokenKind::Return}, {"record", TokenKind::Record},
    {"kind", TokenKind::Kind}, {"Maybe", TokenKind::Maybe},
    {"none", TokenKind::None}, {"present", TokenKind::Present},
    {"true", TokenKind::True}, {"false", TokenKind::False},
    {"attempt", TokenKind::Attempt}, {"recover", TokenKind::Recover},
    {"finally", TokenKind::Finally}, {"throw", TokenKind::Throw},
    {"match", TokenKind::Match}, {"route", TokenKind::Route},
    {"as", TokenKind::As}, {"own", TokenKind::Own},
    {"borrow", TokenKind::Borrow}, {"share", TokenKind::Share},
    {"release", TokenKind::Release}, {"spawn", TokenKind::Spawn},
    {"await", TokenKind::Await}, {"relay", TokenKind::Relay},
    {"channel", TokenKind::Channel},
    {"Void", TokenKind::Void}, {"Integer", TokenKind::Integer},
    {"Decimal", TokenKind::Decimal}, {"Boolean", TokenKind::Boolean},
    {"Character", TokenKind::Character}, {"String", TokenKind::String},
    {"Array", TokenKind::Array}, {"Function", TokenKind::Function},
    {"Seq", TokenKind::Seq}
};

bool is_ascii_digit(char c) {
    return c >= '0' && c <= '9';
}

bool is_ascii_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool is_identifier_start(char c) {
    return c == '_' || is_ascii_alpha(c) || static_cast<unsigned char>(c) >= 0x80;
}

bool is_identifier_part(char c) {
    return c == '_' || is_ascii_alpha(c) || is_ascii_digit(c) ||
           static_cast<unsigned char>(c) >= 0x80;
}

} // namespace

Lexer::Lexer(SourceText source) : source_(std::move(source)) {}

std::vector<Token> Lexer::scan() {
    std::vector<Token> tokens;
    const std::string& text = source_.text;
    std::size_t i = 0;
    std::size_t line = 1;
    std::size_t column = 1;

    auto advance = [&]() {
        char c = text[i++];
        if (c == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
        return c;
    };

    auto emit = [&](TokenKind kind, std::size_t offset, std::size_t start_line,
                     std::size_t start_column, std::string lexeme) {
        tokens.push_back({kind, std::move(lexeme), offset, start_line, start_column});
    };

    while (i < text.size()) {
        char c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
            continue;
        }

        if (c == ';') {
            while (i < text.size() && text[i] != '\n') advance();
            continue;
        }

        if (c == '@' && i + 1 < text.size() && text[i + 1] == '[') {
            std::size_t start_line = line;
            std::size_t start_column = column;
            advance();
            advance();
            std::size_t depth = 1;
            while (i < text.size() && depth > 0) {
                if (text[i] == '@' && i + 1 < text.size() && text[i + 1] == '[') {
                    advance();
                    advance();
                    ++depth;
                } else if (text[i] == ']' && i + 1 < text.size() && text[i + 1] == '@') {
                    advance();
                    advance();
                    --depth;
                } else {
                    advance();
                }
            }
            if (depth != 0) {
                diagnostics_.push_back({
                    Severity::Error, "lexer", "B1001",
                    "unterminated block comment", source_.path,
                    start_line, start_column, 2
                });
            }
            continue;
        }

        std::size_t start = i;
        std::size_t start_line = line;
        std::size_t start_column = column;

        if (is_identifier_start(c)) {
            advance();
            while (i < text.size() && is_identifier_part(text[i])) advance();
            std::string lexeme = text.substr(start, i - start);
            auto keyword = keywords.find(lexeme);
            emit(keyword == keywords.end() ? TokenKind::Identifier : keyword->second,
                 start, start_line, start_column, lexeme);
            continue;
        }

        if (is_ascii_digit(c)) {
            bool decimal = false;
            advance();
            while (i < text.size() && (is_ascii_digit(text[i]) || text[i] == '_')) advance();
            if (i < text.size() && text[i] == '.') {
                decimal = true;
                advance();
                if (i >= text.size() || !is_ascii_digit(text[i])) {
                    diagnostics_.push_back({
                        Severity::Error, "lexer", "B1002",
                        "decimal literal requires digits after '.'", source_.path,
                        start_line, start_column, i - start
                    });
                }
                while (i < text.size() && (is_ascii_digit(text[i]) || text[i] == '_')) advance();
            }
            if (decimal && i < text.size() && text[i] == '.') {
                diagnostics_.push_back({
                    Severity::Error, "lexer", "B1002",
                    "decimal literal contains multiple decimal points", source_.path,
                    start_line, start_column, i - start + 1
                });
                advance();
                while (i < text.size() && (is_ascii_digit(text[i]) || text[i] == '_')) advance();
            }
            emit(decimal ? TokenKind::DecimalLiteral : TokenKind::IntegerLiteral,
                 start, start_line, start_column, text.substr(start, i - start));
            continue;
        }

        if (c == '"') {
            advance();
            std::string value;
            bool closed = false;
            while (i < text.size()) {
                char ch = advance();
                if (ch == '"') {
                    closed = true;
                    break;
                }
                if (ch == '\\') {
                    if (i >= text.size()) break;
                    char escaped = advance();
                    switch (escaped) {
                        case 'n': value.push_back('\n'); break;
                        case 'r': value.push_back('\r'); break;
                        case 't': value.push_back('\t'); break;
                        case '\\': value.push_back('\\'); break;
                        case '"': value.push_back('"'); break;
                        default:
                            diagnostics_.push_back({
                                Severity::Error, "lexer", "B1003",
                                "unsupported string escape", source_.path,
                                line, column - 1, 2
                            });
                            value.push_back(escaped);
                    }
                } else {
                    value.push_back(ch);
                }
            }
            if (!closed) {
                diagnostics_.push_back({
                    Severity::Error, "lexer", "B1004",
                    "unterminated string literal", source_.path,
                    start_line, start_column, i - start
                });
            }
            emit(TokenKind::StringLiteral, start, start_line, start_column,
                 std::string(text, start, i - start));
            continue;
        }

        if (c == '\'') {
            advance();
            std::string value;
            bool closed = false;
            while (i < text.size()) {
                char ch = advance();
                if (ch == '\'') {
                    closed = true;
                    break;
                }
                if (ch == '\\') {
                    if (i >= text.size()) break;
                    char escaped = advance();
                    value.push_back(escaped == 'n' ? '\n' : escaped);
                } else {
                    value.push_back(ch);
                }
            }
            if (!closed || value.empty()) {
                diagnostics_.push_back({
                    Severity::Error, "lexer", "B1005",
                    "character literal must contain exactly one character", source_.path,
                    start_line, start_column, i - start
                });
            }
            emit(TokenKind::CharacterLiteral, start, start_line, start_column,
                 std::string(text, start, i - start));
            continue;
        }

        auto two = [&](char first, char second) {
            return i + 1 < text.size() && text[i] == first && text[i + 1] == second;
        };

        if (two('<', '-')) {
            advance(); advance();
            emit(TokenKind::BindArrow, start, start_line, start_column, "<-");
        } else if (two('-', '>')) {
            advance(); advance();
            emit(TokenKind::ReturnArrow, start, start_line, start_column, "->");
        } else if (two('=', '>')) {
            advance(); advance();
            emit(TokenKind::PatternArrow, start, start_line, start_column, "=>");
        } else if (two('~', '>')) {
            advance(); advance();
            emit(TokenKind::Pipeline, start, start_line, start_column, "~>");
        } else if (two('<', '|')) {
            advance(); advance();
            emit(TokenKind::LeftBand, start, start_line, start_column, "<|");
        } else if (two('|', '>')) {
            advance(); advance();
            emit(TokenKind::RightBand, start, start_line, start_column, "|>");
        } else if (two(':', ':')) {
            advance(); advance();
            emit(TokenKind::DoubleColon, start, start_line, start_column, "::");
        } else if (two('=', '=')) {
            advance(); advance();
            emit(TokenKind::Equal, start, start_line, start_column, "==");
        } else if (two('!', '=')) {
            advance(); advance();
            emit(TokenKind::NotEqual, start, start_line, start_column, "!=");
        } else if (two('<', '=')) {
            advance(); advance();
            emit(TokenKind::LessEqual, start, start_line, start_column, "<=");
        } else if (two('>', '=')) {
            advance(); advance();
            emit(TokenKind::GreaterEqual, start, start_line, start_column, ">=");
        } else if (two('&', '&')) {
            advance(); advance();
            emit(TokenKind::And, start, start_line, start_column, "&&");
        } else if (two('|', '|')) {
            advance(); advance();
            emit(TokenKind::Or, start, start_line, start_column, "||");
        } else {
            advance();
            TokenKind kind = TokenKind::Invalid;
            switch (c) {
                case '(': kind = TokenKind::LeftParen; break;
                case ')': kind = TokenKind::RightParen; break;
                case '[': kind = TokenKind::LeftBracket; break;
                case ']': kind = TokenKind::RightBracket; break;
                case ',': kind = TokenKind::Comma; break;
                case ':': kind = TokenKind::Colon; break;
                case ';': kind = TokenKind::Semicolon; break;
                case '.': kind = TokenKind::Dot; break;
                case '?': kind = TokenKind::Question; break;
                case '&': kind = TokenKind::Ampersand; break;
                case '+': kind = TokenKind::Plus; break;
                case '-': kind = TokenKind::Minus; break;
                case '*': kind = TokenKind::Star; break;
                case '/': kind = TokenKind::Slash; break;
                case '%': kind = TokenKind::Percent; break;
                case '<': kind = TokenKind::Less; break;
                case '>': kind = TokenKind::Greater; break;
                case '!': kind = TokenKind::Bang; break;
                default:
                    diagnostics_.push_back({
                        Severity::Error, "lexer", "B1000",
                        "unexpected character", source_.path,
                        start_line, start_column, 1
                    });
            }
            emit(kind, start, start_line, start_column, std::string(1, c));
        }
    }

    emit(TokenKind::EndOfFile, i, line, column, "");
    return tokens;
}

const std::vector<Diagnostic>& Lexer::diagnostics() const {
    return diagnostics_;
}

const char* token_kind_name(TokenKind kind) {
    switch (kind) {
        case TokenKind::EndOfFile: return "EndOfFile";
        case TokenKind::Identifier: return "Identifier";
        case TokenKind::IntegerLiteral: return "IntegerLiteral";
        case TokenKind::DecimalLiteral: return "DecimalLiteral";
        case TokenKind::StringLiteral: return "StringLiteral";
        case TokenKind::CharacterLiteral: return "CharacterLiteral";
        case TokenKind::LeftBand: return "LeftBand";
        case TokenKind::RightBand: return "RightBand";
        case TokenKind::BindArrow: return "BindArrow";
        case TokenKind::ReturnArrow: return "ReturnArrow";
        case TokenKind::Pipeline: return "Pipeline";
        case TokenKind::Invalid: return "Invalid";
        default: return "KeywordOrOperator";
    }
}

} // namespace bhasa
