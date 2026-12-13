#include "bhasa/lexer.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (condition) {
        std::cout << "PASS " << name << "\n";
    } else {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}

bhasa::Lexer make_lexer(const std::string& source) {
    return bhasa::Lexer(bhasa::read_source_text("test.bhasa", source));
}

} // namespace

int main() {
    {
        bhasa::Lexer lexer = make_lexer(
            "bind value: Integer <- 42\nfixed pi: Decimal <- 3.14");
        std::vector<bhasa::Token> tokens = lexer.scan();
        expect(tokens.size() == 13, "keyword variable and numeric token count");
        expect(tokens[0].kind == bhasa::TokenKind::Bind, "bind keyword");
        expect(tokens[2].kind == bhasa::TokenKind::Colon, "colon separator");
        expect(tokens[3].kind == bhasa::TokenKind::Integer, "Integer type");
        expect(tokens[4].kind == bhasa::TokenKind::BindArrow, "bind arrow");
        expect(tokens[5].kind == bhasa::TokenKind::IntegerLiteral, "integer literal");
        expect(tokens[12].kind == bhasa::TokenKind::EndOfFile, "end of file");
        expect(lexer.diagnostics().empty(), "no diagnostics for declarations");
    }

    {
        bhasa::Lexer lexer = make_lexer("<| value ~> deed() => 7 |>");
        std::vector<bhasa::Token> tokens = lexer.scan();
        expect(tokens[0].kind == bhasa::TokenKind::LeftBand, "left band");
        expect(tokens[2].kind == bhasa::TokenKind::Pipeline, "pipeline operator");
        expect(tokens[3].kind == bhasa::TokenKind::Deed, "deed keyword");
        expect(tokens[6].kind == bhasa::TokenKind::PatternArrow, "pattern arrow");
        expect(tokens[8].kind == bhasa::TokenKind::RightBand, "right band");
    }

    {
        bhasa::Lexer lexer = make_lexer(
            "@[ outer @[ inner ]@ ]@\nbind text <- \"Namaste\\nB\"");
        std::vector<bhasa::Token> tokens = lexer.scan();
        expect(lexer.diagnostics().empty(), "nested block comments");
        expect(tokens.size() == 5, "nested comments consume source");
        expect(tokens[0].kind == bhasa::TokenKind::Bind, "first token after comment");
        expect(tokens[3].kind == bhasa::TokenKind::StringLiteral, "escaped string literal");
    }

    {
        bhasa::Lexer lexer = make_lexer("; comment\nrecord Person <| name: String |>");
        std::vector<bhasa::Token> tokens = lexer.scan();
        expect(tokens[0].kind == bhasa::TokenKind::Record, "record after line comment");
        expect(tokens[2].kind == bhasa::TokenKind::LeftBand, "record left band");
        expect(tokens[6].kind == bhasa::TokenKind::RightBand, "record right band");
    }

    {
        bhasa::Lexer lexer = make_lexer("`");
        lexer.scan();
        expect(lexer.diagnostics().size() == 1, "unexpected character diagnostic");
        expect(lexer.diagnostics()[0].code == "B1000", "unexpected character code");
        expect(lexer.diagnostics()[0].line == 1 && lexer.diagnostics()[0].column == 1,
               "unexpected character position");
    }

    {
        bhasa::Lexer lexer = make_lexer("bind x <- 12.3.4");
        lexer.scan();
        expect(lexer.diagnostics().size() >= 1, "malformed decimal diagnostic");
        expect(lexer.diagnostics()[0].code == "B1002", "malformed decimal code");
    }

    {
        bhasa::Lexer lexer = make_lexer("@[ unfinished");
        lexer.scan();
        expect(lexer.diagnostics().size() == 1, "unterminated comment diagnostic");
        expect(lexer.diagnostics()[0].code == "B1001", "unterminated comment code");
    }

    {
        bhasa::Lexer lexer = make_lexer("bind नाम <- \"भारत\"");
        std::vector<bhasa::Token> tokens = lexer.scan();
        expect(tokens[1].kind == bhasa::TokenKind::Identifier, "UTF-8 identifier");
        expect(lexer.diagnostics().empty(), "UTF-8 source accepted");
    }

    {
        bhasa::Lexer lexer = make_lexer("a == b != c <= d >= e && f || g");
        std::vector<bhasa::Token> tokens = lexer.scan();
        expect(tokens[1].kind == bhasa::TokenKind::Equal, "equal operator");
        expect(tokens[3].kind == bhasa::TokenKind::NotEqual, "not equal operator");
        expect(tokens[5].kind == bhasa::TokenKind::LessEqual, "less equal operator");
        expect(tokens[7].kind == bhasa::TokenKind::GreaterEqual, "greater equal operator");
        expect(tokens[9].kind == bhasa::TokenKind::And, "logical and operator");
        expect(tokens[11].kind == bhasa::TokenKind::Or, "logical or operator");
    }

    std::cout << "Lexer failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
