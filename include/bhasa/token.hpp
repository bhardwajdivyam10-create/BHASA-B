#pragma once

#include <cstddef>
#include <string>

namespace bhasa {

enum class TokenKind {
    EndOfFile,

    Identifier,
    IntegerLiteral,
    DecimalLiteral,
    StringLiteral,
    CharacterLiteral,

    Module, Use, Bind, Fixed, Deed, Yield, When, Otherwise, Else, Repeat, While, For,
    In, Return, Record, Kind, Maybe, None, Present, True, False, Attempt, Recover,
    Finally, Throw, Match, Route, As, Own, Borrow, Share, Release, Spawn, Await,
    Relay, Channel, Void, Integer, Decimal, Boolean, Character, String, Array,
    Function, Seq, IntegerType,

    LeftParen, RightParen, LeftBracket, RightBracket,
    LeftBand, RightBand,
    Comma, Colon, Semicolon, Dot, DoubleColon, Question, Ampersand, Arrow,
    BindArrow, ReturnArrow, PatternArrow, Pipeline, Assign,
    Plus, Minus, Star, Slash, Percent,
    Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual,
    And, Or, Bang,

    Invalid
};

struct Token {
    TokenKind kind;
    std::string text;
    std::size_t offset;
    std::size_t line;
    std::size_t column;
};

const char* token_kind_name(TokenKind kind);

} // namespace bhasa
