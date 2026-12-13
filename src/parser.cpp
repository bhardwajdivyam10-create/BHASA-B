#include "bhasa/parser.hpp"

#include <stdexcept>
#include <utility>

namespace bhasa {

namespace {

SourceSpan span_from(const Token& token, std::size_t length = 0) {
    return {token.offset, token.line, token.column, length};
}

bool expression_starter(TokenKind kind) {
    return kind == TokenKind::Identifier || kind == TokenKind::IntegerLiteral ||
           kind == TokenKind::DecimalLiteral || kind == TokenKind::StringLiteral ||
           kind == TokenKind::CharacterLiteral || kind == TokenKind::True ||
           kind == TokenKind::False || kind == TokenKind::None ||
           kind == TokenKind::Present || kind == TokenKind::LeftParen ||
           kind == TokenKind::LeftBracket || kind == TokenKind::Minus ||
           kind == TokenKind::Bang || kind == TokenKind::Ampersand;
}

bool statement_starter(TokenKind kind) {
    return kind == TokenKind::Bind || kind == TokenKind::Fixed ||
           kind == TokenKind::Yield || kind == TokenKind::Return ||
           kind == TokenKind::Throw || kind == TokenKind::When ||
           kind == TokenKind::Repeat || kind == TokenKind::While ||
           kind == TokenKind::For || kind == TokenKind::Attempt ||
           kind == TokenKind::Spawn || kind == TokenKind::Await ||
           kind == TokenKind::Identifier || kind == TokenKind::Semicolon;
}

std::string decode_literal_body(const std::string& token,
                                char delimiter) {
    if (token.size() < 2 || token.front() != delimiter ||
        token.back() != delimiter) {
        return token;
    }
    std::string value;
    for (std::size_t i = 1; i + 1 < token.size(); ++i) {
        char ch = token[i];
        if (ch == '\\' && i + 2 < token.size()) {
            const char escaped = token[++i];
            switch (escaped) {
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                case '\\': value.push_back('\\'); break;
                case '"': value.push_back('"'); break;
                case '\'': value.push_back('\''); break;
                default: value.push_back(escaped); break;
            }
        } else {
            value.push_back(ch);
        }
    }
    return value;
}

} // namespace

Parser::Parser(SourceText source, std::vector<Token> tokens)
    : source_(std::move(source)), tokens_(std::move(tokens)) {}

const Token& Parser::current() const {
    return tokens_[current_];
}

const Token& Parser::previous() const {
    return tokens_[current_ > 0 ? current_ - 1 : 0];
}

bool Parser::check(TokenKind kind) const {
    return current().kind == kind;
}

bool Parser::match(TokenKind kind) {
    if (!check(kind)) return false;
    ++current_;
    return true;
}

const Token& Parser::consume(TokenKind kind, const std::string& message) {
    if (check(kind)) {
        const Token& token = current();
        ++current_;
        return token;
    }
    add_error(current(), "B2001", message);
    return current();
}

bool Parser::is_at_end() const {
    return current().kind == TokenKind::EndOfFile;
}

void Parser::add_error(const Token& token, const std::string& code,
                       const std::string& message) {
    diagnostics_.push_back({
        Severity::Error, "parser", code, message, source_.path,
        token.line, token.column, token.text.empty() ? 1 : token.text.size()
    });
}

void Parser::synchronize_declaration() {
    ++current_;
    while (!is_at_end()) {
        if (previous().kind == TokenKind::RightBand) return;
        switch (current().kind) {
            case TokenKind::Module:
            case TokenKind::Use:
            case TokenKind::Bind:
            case TokenKind::Fixed:
            case TokenKind::Deed:
            case TokenKind::Record:
            case TokenKind::Kind:
                return;
            default:
                ++current_;
        }
    }
}

void Parser::synchronize_statement() {
    ++current_;
    while (!is_at_end() && current().kind != TokenKind::RightBand) {
        if (statement_starter(current().kind)) return;
        ++current_;
    }
}

std::unique_ptr<ModuleDocument> Parser::parse() {
    auto module = std::make_unique<ModuleDocument>();
    module->span = span_from(tokens_.empty() ? Token{} : tokens_.front());

    while (!is_at_end()) {
        if (match(TokenKind::Module)) {
            if (!check(TokenKind::Identifier)) {
                add_error(current(), "B2002", "module must be followed by a qualified name");
                synchronize_declaration();
                continue;
            }
            std::string name = current().text;
            ++current_;
            while (match(TokenKind::Dot)) {
                if (!check(TokenKind::Identifier)) {
                    add_error(current(), "B2003", "expected name after '.' in module name");
                    break;
                }
                name += ".";
                name += current().text;
                ++current_;
            }
            module->module_name = name;
            continue;
        }

        if (match(TokenKind::Use)) {
            ImportDeclaration import;
            import.span = span_from(previous());
            if (!check(TokenKind::Identifier) && current().kind != TokenKind::DoubleColon) {
                add_error(current(), "B2004", "use must specify a module name");
            } else {
                while (check(TokenKind::Identifier) || check(TokenKind::DoubleColon) ||
                       check(TokenKind::Dot)) {
                    if (check(TokenKind::Identifier) && current().text == "main") break;
                    if (check(TokenKind::Identifier)) import.module_name += current().text;
                    if (check(TokenKind::DoubleColon)) import.module_name += "::";
                    if (check(TokenKind::Dot)) import.module_name += ".";
                    ++current_;
                }
                if (match(TokenKind::LeftBracket)) {
                    if (!check(TokenKind::RightBracket)) {
                        do {
                            if (check(TokenKind::Identifier)) {
                                import.names.push_back(current().text);
                                ++current_;
                            } else {
                                add_error(current(), "B2005", "expected imported name");
                                break;
                            }
                        } while (match(TokenKind::Comma));
                    }
                    consume(TokenKind::RightBracket, "expected ']' after import list");
                }
            }
            module->imports.push_back(std::move(import));
            continue;
        }

        auto declaration = parse_declaration();
        if (declaration) {
            module->declarations.push_back(std::move(declaration));
        } else {
            if (is_at_end()) break;
            add_error(current(), "B2006", "unexpected top-level token");
            synchronize_declaration();
        }
    }
    return module;
}

std::unique_ptr<AstNode> Parser::parse_declaration() {
    if (match(TokenKind::Bind) || match(TokenKind::Fixed)) {
        bool fixed = previous().kind == TokenKind::Fixed;
        auto declaration = std::make_unique<BindDeclaration>();
        declaration->fixed = fixed;
        declaration->span = span_from(previous());
        if (!check(TokenKind::Identifier)) {
            add_error(current(), "B2010", "binding requires a name");
        } else {
            declaration->name = current().text;
            declaration->span.length = current().text.size();
            ++current_;
        }
        if (match(TokenKind::Colon)) declaration->type = parse_type();
        consume(TokenKind::BindArrow, "binding requires '<-' followed by a value");
        declaration->value = parse_expression();
        return declaration;
    }

    if (match(TokenKind::Deed)) {
        auto declaration = std::make_unique<DeedDeclaration>();
        declaration->span = span_from(previous());
        if (check(TokenKind::Identifier)) {
            declaration->name = current().text;
            ++current_;
        } else {
            add_error(current(), "B2011", "deed requires a name");
        }
        consume(TokenKind::LeftParen, "expected '(' after deed name");
        if (!check(TokenKind::RightParen)) {
            do {
                Parameter parameter;
                if (check(TokenKind::Identifier)) {
                    parameter.name = current().text;
                    parameter.span = span_from(current());
                    ++current_;
                } else {
                    add_error(current(), "B2012", "parameter requires a name");
                }
                consume(TokenKind::Colon, "parameter requires ':' and a type");
                parameter.type = parse_type();
                declaration->parameters.push_back(std::move(parameter));
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightParen, "expected ')' after deed parameters");
        if (match(TokenKind::ReturnArrow)) declaration->return_type = parse_type();
        declaration->body = parse_band();
        return declaration;
    }

    if (match(TokenKind::Record)) {
        auto declaration = std::make_unique<RecordDeclaration>();
        declaration->span = span_from(previous());
        if (check(TokenKind::Identifier)) {
            declaration->name = current().text;
            ++current_;
        } else {
            add_error(current(), "B2013", "record requires a name");
        }
        consume(TokenKind::LeftBand, "record requires a '<|' field band");
        while (!check(TokenKind::RightBand) && !is_at_end()) {
            RecordField field;
            if (check(TokenKind::Identifier)) {
                field.name = current().text;
                field.span = span_from(current());
                ++current_;
            } else {
                add_error(current(), "B2014", "record field requires a name");
                synchronize_statement();
                continue;
            }
            consume(TokenKind::Colon, "record field requires ':' and a type");
            field.type = parse_type();
            declaration->fields.push_back(std::move(field));
        }
        consume(TokenKind::RightBand, "expected '|>' to close record");
        return declaration;
    }

    if (match(TokenKind::Kind)) {
        auto declaration = std::make_unique<KindDeclaration>();
        declaration->span = span_from(previous());
        if (check(TokenKind::Identifier)) {
            declaration->name = current().text;
            ++current_;
        } else {
            add_error(current(), "B2015", "kind requires a name");
        }
        if (match(TokenKind::Less)) {
            do {
                if (check(TokenKind::Identifier)) {
                    declaration->parameters.push_back(current().text);
                    ++current_;
                } else {
                    add_error(current(), "B2016", "generic parameter requires a name");
                }
            } while (match(TokenKind::Comma));
            consume(TokenKind::Greater, "expected '>' after generic parameters");
        }
        return declaration;
    }

    if (check(TokenKind::Identifier) && current().text == "main") {
        const Token& main = current();
        ++current_;
        auto entry = std::make_unique<EntryDeclaration>();
        entry->span = span_from(main);
        entry->body = parse_band();
        return entry;
    }

    return nullptr;
}

std::unique_ptr<Band> Parser::parse_band(bool required) {
    if (!check(TokenKind::LeftBand)) {
        if (required) add_error(current(), "B2020", "expected '<|' to open a statement band");
        return nullptr;
    }
    const Token& left = current();
    ++current_;
    auto band = std::make_unique<Band>();
    band->span = span_from(left);
    while (!check(TokenKind::RightBand) && !is_at_end()) {
        if (match(TokenKind::Semicolon)) continue;
        auto statement = parse_statement();
        if (statement) {
            band->statements.push_back(std::move(statement));
        } else {
            if (is_at_end()) break;
            synchronize_statement();
        }
    }
    if (match(TokenKind::RightBand)) return band;
    if (required) add_error(current(), "B2021", "expected '|>' to close statement band");
    return band;
}

std::unique_ptr<Statement> Parser::parse_statement() {
    if (match(TokenKind::Semicolon)) return nullptr;

    if (match(TokenKind::Bind) || match(TokenKind::Fixed)) {
        bool fixed = previous().kind == TokenKind::Fixed;
        auto node = std::make_unique<BindStatement>();
        node->fixed = fixed;
        node->span = span_from(previous());
        if (check(TokenKind::Identifier)) {
            node->name = current().text;
            ++current_;
        } else {
            add_error(current(), "B2030", "binding requires a name");
        }
        if (match(TokenKind::Colon)) node->type = parse_type();
        consume(TokenKind::BindArrow, "binding requires '<-' followed by a value");
        node->value = parse_expression();
        return node;
    }

    if (match(TokenKind::Yield)) {
        auto node = std::make_unique<YieldStatement>();
        node->span = span_from(previous());
        node->value = parse_expression();
        return node;
    }

    if (match(TokenKind::Return)) {
        auto node = std::make_unique<ReturnStatement>();
        node->span = span_from(previous());
        node->value = parse_expression();
        return node;
    }

    if (match(TokenKind::Throw)) {
        auto node = std::make_unique<ThrowStatement>();
        node->span = span_from(previous());
        node->value = parse_expression();
        return node;
    }

    if (match(TokenKind::When)) {
        auto node = std::make_unique<WhenStatement>();
        node->span = span_from(previous());
        node->condition = parse_expression();
        node->then_band = parse_band();
        if (match(TokenKind::Otherwise) || match(TokenKind::Else)) {
            node->otherwise_band = parse_band();
        }
        return node;
    }

    if (match(TokenKind::Repeat)) {
        auto node = std::make_unique<RepeatStatement>();
        node->span = span_from(previous());
        node->count = parse_expression();
        node->body = parse_band();
        return node;
    }

    if (match(TokenKind::While)) {
        auto node = std::make_unique<WhileStatement>();
        node->span = span_from(previous());
        node->condition = parse_expression();
        node->body = parse_band();
        return node;
    }

    if (match(TokenKind::For)) {
        auto node = std::make_unique<ForStatement>();
        node->span = span_from(previous());
        if (check(TokenKind::Identifier)) {
            node->name = current().text;
            ++current_;
        } else {
            add_error(current(), "B2031", "for loop requires an iteration name");
        }
        consume(TokenKind::In, "for loop requires 'in'");
        node->collection = parse_expression();
        node->body = parse_band();
        return node;
    }

    if (match(TokenKind::Attempt)) {
        auto node = std::make_unique<AttemptStatement>();
        node->span = span_from(previous());
        node->attempt_band = parse_band();
        if (match(TokenKind::Recover)) {
            if (check(TokenKind::Identifier)) {
                node->recovery_name = current().text;
                ++current_;
            } else {
                add_error(current(), "B2032", "recover requires an error name");
            }
            node->recovery_band = parse_band();
        }
        if (match(TokenKind::Finally)) node->finally_band = parse_band();
        return node;
    }

    if (match(TokenKind::Spawn)) {
        auto node = std::make_unique<SpawnStatement>();
        node->span = span_from(previous());
        node->task = parse_expression();
        return node;
    }

    if (match(TokenKind::Await)) {
        auto node = std::make_unique<AwaitStatement>();
        node->span = span_from(previous());
        node->task = parse_expression();
        return node;
    }

    if (check(TokenKind::Identifier) && current().text == "show") {
        const Token& show = current();
        ++current_;
        auto node = std::make_unique<ShowStatement>();
        node->span = span_from(show);
        node->value = parse_expression();
        return node;
    }

    if (expression_starter(current().kind)) {
        auto node = std::make_unique<ExpressionStatement>();
        node->span = span_from(current());
        node->expression = parse_expression();
        return node;
    }

    add_error(current(), "B2033", "expected a statement");
    return nullptr;
}

std::unique_ptr<Expression> Parser::parse_expression() {
    return parse_pipeline();
}

std::unique_ptr<Expression> Parser::parse_pipeline() {
    auto expression = parse_logical_or();
    while (match(TokenKind::Pipeline)) {
        auto result = std::make_unique<BinaryExpression>();
        result->span = span_from(previous());
        result->op = "~>";
        result->left = std::move(expression);
        result->right = parse_logical_or();
        expression = std::move(result);
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_logical_or() {
    auto expression = parse_logical_and();
    while (match(TokenKind::Or)) {
        auto result = std::make_unique<BinaryExpression>();
        result->span = span_from(previous());
        result->op = "||";
        result->left = std::move(expression);
        result->right = parse_logical_and();
        expression = std::move(result);
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_logical_and() {
    auto expression = parse_equality();
    while (match(TokenKind::And)) {
        auto result = std::make_unique<BinaryExpression>();
        result->span = span_from(previous());
        result->op = "&&";
        result->left = std::move(expression);
        result->right = parse_equality();
        expression = std::move(result);
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_equality() {
    auto expression = parse_comparison();
    while (check(TokenKind::Equal) || check(TokenKind::NotEqual)) {
        Token op = current();
        ++current_;
        auto result = std::make_unique<BinaryExpression>();
        result->span = span_from(op);
        result->op = op.text;
        result->left = std::move(expression);
        result->right = parse_comparison();
        expression = std::move(result);
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_comparison() {
    auto expression = parse_additive();
    while (check(TokenKind::Less) || check(TokenKind::LessEqual) ||
           check(TokenKind::Greater) || check(TokenKind::GreaterEqual)) {
        Token op = current();
        ++current_;
        auto result = std::make_unique<BinaryExpression>();
        result->span = span_from(op);
        result->op = op.text;
        result->left = std::move(expression);
        result->right = parse_additive();
        expression = std::move(result);
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_additive() {
    auto expression = parse_multiplicative();
    while (check(TokenKind::Plus) || check(TokenKind::Minus)) {
        Token op = current();
        ++current_;
        auto result = std::make_unique<BinaryExpression>();
        result->span = span_from(op);
        result->op = op.text;
        result->left = std::move(expression);
        result->right = parse_multiplicative();
        expression = std::move(result);
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_multiplicative() {
    auto expression = parse_unary();
    while (check(TokenKind::Star) || check(TokenKind::Slash) || check(TokenKind::Percent)) {
        Token op = current();
        ++current_;
        auto result = std::make_unique<BinaryExpression>();
        result->span = span_from(op);
        result->op = op.text;
        result->left = std::move(expression);
        result->right = parse_unary();
        expression = std::move(result);
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_unary() {
    if (check(TokenKind::Minus) || check(TokenKind::Bang) || check(TokenKind::Ampersand)) {
        Token op = current();
        ++current_;
        auto node = std::make_unique<UnaryExpression>();
        node->span = span_from(op);
        node->op = op.text;
        node->operand = parse_unary();
        return node;
    }
    return parse_postfix();
}

std::unique_ptr<Expression> Parser::parse_postfix() {
    auto expression = parse_primary();
    while (true) {
        if (match(TokenKind::Dot)) {
            if (!check(TokenKind::Identifier)) {
                add_error(current(), "B2040", "member access requires a field name");
                break;
            }
            auto member = std::make_unique<MemberExpression>();
            member->span = span_from(previous());
            member->object = std::move(expression);
            member->member = current().text;
            ++current_;
            expression = std::move(member);
        } else if (match(TokenKind::LeftParen)) {
            auto call = std::make_unique<CallExpression>();
            call->span = span_from(previous());
            call->callee = std::move(expression);
            if (!check(TokenKind::RightParen)) {
                do {
                    call->arguments.push_back(parse_expression());
                } while (match(TokenKind::Comma));
            }
            consume(TokenKind::RightParen, "expected ')' after call arguments");
            expression = std::move(call);
        } else if (match(TokenKind::LeftBracket)) {
            auto index = std::make_unique<IndexExpression>();
            index->span = span_from(previous());
            index->object = std::move(expression);
            index->index = parse_expression();
            consume(TokenKind::RightBracket, "expected ']' after index");
            expression = std::move(index);
        } else {
            break;
        }
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parse_primary() {
    const Token& token = current();

    if (match(TokenKind::IntegerLiteral) || match(TokenKind::DecimalLiteral) ||
        match(TokenKind::StringLiteral) || match(TokenKind::CharacterLiteral)) {
        auto node = std::make_unique<LiteralExpression>();
        node->span = span_from(previous());
        node->text = decode_literal_body(previous().text, '"');
        if (previous().kind == TokenKind::IntegerLiteral) node->kind = LiteralExpression::Kind::Integer;
        else if (previous().kind == TokenKind::DecimalLiteral) node->kind = LiteralExpression::Kind::Decimal;
        else if (previous().kind == TokenKind::CharacterLiteral) {
            node->kind = LiteralExpression::Kind::Character;
            node->text = decode_literal_body(previous().text, '\'');
        }
        else node->kind = LiteralExpression::Kind::String;
        return node;
    }

    if (match(TokenKind::True) || match(TokenKind::False)) {
        auto node = std::make_unique<LiteralExpression>();
        node->span = span_from(previous());
        node->kind = LiteralExpression::Kind::Boolean;
        node->text = previous().text;
        return node;
    }

    if (match(TokenKind::None)) {
        auto node = std::make_unique<LiteralExpression>();
        node->span = span_from(previous());
        node->kind = LiteralExpression::Kind::None;
        node->text = "none";
        return node;
    }

    if (match(TokenKind::Present) || match(TokenKind::Identifier)) {
        auto node = std::make_unique<NameExpression>();
        node->span = span_from(previous());
        node->name = previous().text;
        return node;
    }

    if (match(TokenKind::LeftParen)) {
        auto expression = parse_expression();
        consume(TokenKind::RightParen, "expected ')' after grouped expression");
        return expression;
    }

    if (match(TokenKind::LeftBracket)) {
        auto node = std::make_unique<ArrayExpression>();
        node->span = span_from(previous());
        if (!check(TokenKind::RightBracket)) {
            do {
                node->elements.push_back(parse_expression());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBracket, "expected ']' after array elements");
        return node;
    }

    add_error(token, "B2041", "expected an expression");
    ++current_;
    auto fallback = std::make_unique<NameExpression>();
    fallback->span = span_from(token);
    fallback->name = "<invalid>";
    return fallback;
}

std::unique_ptr<TypeNode> Parser::parse_type() {
    auto node = std::make_unique<TypeNode>();
    node->span = span_from(current());

    if (match(TokenKind::Maybe)) {
        node->name = "Maybe";
        if (match(TokenKind::Less)) {
            node->arguments.push_back(parse_type());
            consume(TokenKind::Greater, "expected '>' after Maybe type");
        } else {
            add_error(current(), "B2050", "Maybe requires a generic element type");
        }
    } else if (match(TokenKind::Array) || match(TokenKind::Seq) ||
               match(TokenKind::Integer) || match(TokenKind::Decimal) ||
               match(TokenKind::Boolean) || match(TokenKind::Character) ||
               match(TokenKind::String) || match(TokenKind::Void) ||
               match(TokenKind::Function) || match(TokenKind::Relay) ||
               match(TokenKind::Channel)) {
        node->name = previous().text;
        if (match(TokenKind::Less)) {
            do {
                node->arguments.push_back(parse_type());
            } while (match(TokenKind::Comma));
            consume(TokenKind::Greater, "expected '>' after generic type");
        } else if (node->name == "Array" && match(TokenKind::LeftBracket)) {
            node->arguments.push_back(parse_type());
            consume(TokenKind::RightBracket, "expected ']' after array element type");
        }
    } else if (check(TokenKind::Identifier)) {
        node->name = current().text;
        ++current_;
        if (match(TokenKind::Less)) {
            do {
                node->arguments.push_back(parse_type());
            } while (match(TokenKind::Comma));
            consume(TokenKind::Greater, "expected '>' after generic type");
        }
    } else {
        add_error(current(), "B2051", "expected a type name");
        ++current_;
        node->name = "<invalid>";
    }

    if (match(TokenKind::Question)) node->optional = true;
    return node;
}

const std::vector<Diagnostic>& Parser::diagnostics() const {
    return diagnostics_;
}

} // namespace bhasa
