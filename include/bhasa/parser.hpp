#pragma once

#include "ast.hpp"
#include "diagnostic.hpp"
#include "source_reader.hpp"
#include "token.hpp"

#include <memory>
#include <vector>

namespace bhasa {

class Parser {
public:
    Parser(SourceText source, std::vector<Token> tokens);

    std::unique_ptr<ModuleDocument> parse();
    const std::vector<Diagnostic>& diagnostics() const;

private:
    SourceText source_;
    std::vector<Token> tokens_;
    std::vector<Diagnostic> diagnostics_;
    std::size_t current_ = 0;

    const Token& current() const;
    const Token& previous() const;
    bool check(TokenKind kind) const;
    bool match(TokenKind kind);
    const Token& consume(TokenKind kind, const std::string& message);
    bool is_at_end() const;

    void synchronize_declaration();
    void synchronize_statement();
    void add_error(const Token& token, const std::string& code,
                   const std::string& message);

    std::unique_ptr<AstNode> parse_declaration();
    std::unique_ptr<Statement> parse_statement();
    std::unique_ptr<Band> parse_band(bool required = true);
    std::unique_ptr<Expression> parse_expression();
    std::unique_ptr<Expression> parse_pipeline();
    std::unique_ptr<Expression> parse_logical_or();
    std::unique_ptr<Expression> parse_logical_and();
    std::unique_ptr<Expression> parse_equality();
    std::unique_ptr<Expression> parse_comparison();
    std::unique_ptr<Expression> parse_additive();
    std::unique_ptr<Expression> parse_multiplicative();
    std::unique_ptr<Expression> parse_unary();
    std::unique_ptr<Expression> parse_postfix();
    std::unique_ptr<Expression> parse_primary();
    std::unique_ptr<TypeNode> parse_type();
};

} // namespace bhasa
