#include "bhasa/lexer.hpp"
#include "bhasa/parser.hpp"

#include <iostream>
#include <memory>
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

std::unique_ptr<bhasa::ModuleDocument> parse_text(
    const std::string& text,
    std::vector<bhasa::Diagnostic>& lexer_diagnostics,
    std::vector<bhasa::Diagnostic>& parser_diagnostics) {
    bhasa::SourceText source = bhasa::read_source_text("test.bhasa", text);
    bhasa::Lexer lexer(source);
    std::vector<bhasa::Token> tokens = lexer.scan();
    lexer_diagnostics.assign(lexer.diagnostics().begin(), lexer.diagnostics().end());
    bhasa::Parser parser(source, std::move(tokens));
    auto ast = parser.parse();
    parser_diagnostics.assign(parser.diagnostics().begin(), parser.diagnostics().end());
    return ast;
}

} // namespace

int main() {
    std::vector<bhasa::Diagnostic> lex_errors;
    std::vector<bhasa::Diagnostic> parse_errors;

    {
        auto ast = parse_text(
            "module app.demo\n"
            "use math [abs, floor]\n"
            "bind title: String <- \"BHASA B\"\n"
            "fixed limit: Integer <- 42\n",
            lex_errors, parse_errors);
        expect(lex_errors.empty(), "module lexer integration");
        expect(parse_errors.empty(), "module parser integration");
        expect(ast->module_name == "app.demo", "qualified module AST");
        expect(ast->imports.size() == 1, "one import declaration");
        expect(ast->imports[0].module_name == "math", "import module name");
        expect(ast->imports[0].names.size() == 2, "import symbol list");
        expect(ast->declarations.size() == 2, "top-level bind declarations");
        auto* bind = dynamic_cast<bhasa::BindDeclaration*>(ast->declarations[0].get());
        auto* fixed = dynamic_cast<bhasa::BindDeclaration*>(ast->declarations[1].get());
        expect(bind && bind->name == "title", "mutable bind AST");
        expect(fixed && fixed->fixed && fixed->name == "limit", "fixed bind AST");
    }

    {
        auto ast = parse_text(
            "module greeting\n"
            "deed greet(name: String) -> String\n"
            "  <|\n"
            "    yield \"Namaste \" + name\n"
            "  |>\n"
            "main\n"
            "  <|\n"
            "    repeat 3\n"
            "      <| show greet(\"B\") |>\n"
            "  |>\n",
            lex_errors, parse_errors);
        expect(parse_errors.empty(), "deed and entry syntax");
        expect(ast->declarations.size() == 2, "deed and entry declarations");
        auto* deed = dynamic_cast<bhasa::DeedDeclaration*>(ast->declarations[0].get());
        auto* entry = dynamic_cast<bhasa::EntryDeclaration*>(ast->declarations[1].get());
        expect(deed && deed->name == "greet", "deed name AST");
        expect(deed && deed->parameters.size() == 1, "deed parameter AST");
        expect(deed && deed->parameters[0].name == "name", "parameter name AST");
        expect(deed && deed->return_type && deed->return_type->name == "String",
               "deed return type AST");
        expect(deed && deed->body && deed->body->statements.size() == 1,
               "deed band AST");
        expect(entry && entry->body && entry->body->statements.size() == 1,
               "main entry band AST");
        auto* repeat = entry && entry->body
            ? dynamic_cast<bhasa::RepeatStatement*>(entry->body->statements[0].get())
            : nullptr;
        expect(repeat && repeat->body && repeat->body->statements.size() == 1,
               "nested repeat and show AST");
    }

    {
        auto ast = parse_text(
            "record Person\n"
            "  <|\n"
            "    name: String\n"
            "    age: Integer\n"
            "  |>\n"
            "kind Box<T>\n",
            lex_errors, parse_errors);
        expect(parse_errors.empty(), "record and kind syntax");
        expect(ast->declarations.size() == 2, "record and kind declarations");
        auto* record = dynamic_cast<bhasa::RecordDeclaration*>(ast->declarations[0].get());
        auto* kind = dynamic_cast<bhasa::KindDeclaration*>(ast->declarations[1].get());
        expect(record && record->fields.size() == 2, "record field AST");
        expect(record && record->fields[0].name == "name", "record field name");
        expect(kind && kind->parameters.size() == 1 && kind->parameters[0] == "T",
               "generic kind AST");
    }

    {
        auto ast = parse_text(
            "deed test(x: Maybe<Integer>) -> Array<String>\n"
            "<|\n"
            "  when x != none\n"
            "    <| yield present(1) |>\n"
            "  otherwise\n"
            "    <| yield none |>\n"
            "  while true\n"
            "    <| for item in [1, 2] <| yield item |> |>\n"
            "|>\n",
            lex_errors, parse_errors);
        expect(ast != nullptr, "attempt and loop AST root");
        expect(parse_errors.empty(), "optional, conditions, and loops parse");
    }

    {
        parse_text(
            "deed broken( <|\n",
            lex_errors, parse_errors);
        expect(!parse_errors.empty(), "invalid deed syntax diagnostic");
        expect(parse_errors[0].stage == "parser", "parser diagnostic stage");
    }

    {
        parse_text(
            "bind missing <-\n"
            "fixed valid: Integer <- 7\n"
            "deed also_missing( ) -> <|\n",
            lex_errors, parse_errors);
        expect(!parse_errors.empty(), "multiple syntax diagnostic recovery");
        expect(parse_errors.size() >= 2, "continues after malformed declarations");
    }

    {
        auto ast = parse_text(
            "module lines\n"
            "@[ nested comment ]@\n"
            "main <| show \"hello\" |>\n",
            lex_errors, parse_errors);
        expect(lex_errors.empty(), "lexer comment integration");
        expect(parse_errors.empty(), "compact band integration");
        expect(ast->declarations.size() == 1, "main declaration integration");
    }

    {
        bhasa::SourceText source = bhasa::read_source_text(
            "expression.bhasa",
            "bind result: Integer <- 1 + 2 * 3 == 7 && true");
        bhasa::Lexer lexer(source);
        std::vector<bhasa::Token> tokens = lexer.scan();
        bhasa::Parser parser(source, std::move(tokens));
        auto ast = parser.parse();
        expect(parser.diagnostics().empty(), "precedence expression integration");
        auto* bind = ast->declarations.empty()
            ? nullptr
            : dynamic_cast<bhasa::BindDeclaration*>(ast->declarations[0].get());
        auto* outer = bind && bind->value
            ? dynamic_cast<bhasa::BinaryExpression*>(bind->value.get())
            : nullptr;
        expect(outer && outer->op == "&&", "logical expression root");
    }

    {
        bhasa::SourceText source = bhasa::read_source_text(
            "invalid.bhasa", "bind value 12");
        bhasa::Lexer lexer(source);
        bhasa::Parser parser(source, lexer.scan());
        parser.parse();
        expect(!parser.diagnostics().empty(), "missing bind arrow is diagnosed");
        expect(parser.diagnostics()[0].code == "B2001", "bind arrow diagnostic code");
    }

    std::cout << "Parser failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
