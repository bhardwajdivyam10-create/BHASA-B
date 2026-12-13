#include "bhasa/lexer.hpp"
#include "bhasa/parser.hpp"
#include "bhasa/semantic.hpp"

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

std::pair<std::unique_ptr<bhasa::ModuleDocument>,
          std::vector<bhasa::Diagnostic>>
analyze(const std::string& text) {
    bhasa::SourceText source = bhasa::read_source_text("semantic.bhasa", text);
    bhasa::Lexer lexer(source);
    std::vector<bhasa::Token> tokens = lexer.scan();
    bhasa::Parser parser(source, std::move(tokens));
    auto ast = parser.parse();
    if (!lexer.diagnostics().empty() || !parser.diagnostics().empty()) {
        std::vector<bhasa::Diagnostic> combined;
        combined.insert(combined.end(), lexer.diagnostics().begin(),
                        lexer.diagnostics().end());
        combined.insert(combined.end(), parser.diagnostics().begin(),
                        parser.diagnostics().end());
        return {std::move(ast), std::move(combined)};
    }
    bhasa::SemanticAnalyzer semantic(source, *ast);
    semantic.analyze();
    std::vector<bhasa::Diagnostic> diagnostics(semantic.diagnostics().begin(),
                                               semantic.diagnostics().end());
    return {std::move(ast), std::move(diagnostics)};
}

} // namespace

int main() {
    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "use Math\n"
            "bind title: String <- \"BHASA B\"\n"
            "fixed limit: Integer <- 42\n"
            "deed greet(name: String) -> String\n"
            "<| yield name |>\n"
            "main\n"
            "<| repeat limit <| show greet(title) |> |>\n");
        expect(errors.empty(), "valid semantic program");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| bind value: Integer <- missing |> ");
        expect(!errors.empty(), "undefined identifier diagnosed");
        expect(errors[0].stage == "semantic", "undefined source stage");
        expect(errors[0].code == "B3070", "undefined identifier code");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "bind value: Integer <- 1\n"
            "fixed value: Integer <- 2\n");
        expect(!errors.empty(), "duplicate binding diagnosed");
        expect(errors[0].code == "B3031", "duplicate binding code");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "deed add(a: Integer, a: Integer) -> Integer\n"
            "<| yield a + 1 |>\n"
            "main <| show add(1) |>\n");
        expect(!errors.empty(), "duplicate parameter diagnosed");
        expect(errors[0].code == "B3022", "duplicate parameter code");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| show add(1) |>\n");
        expect(!errors.empty(), "undefined deed call diagnosed");
        expect(errors[0].code == "B3079", "undefined deed call code");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "deed add(a: Integer, b: Integer) -> Integer\n"
            "<| yield a + b |>\n"
            "main <| show add(1) |>\n");
        bool arity = false;
        for (const auto& error : errors) {
            arity |= error.code == "B3081";
        }
        expect(arity, "invalid deed call arity diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "record Person <| name: String age: Integer |>\n"
            "record Person <| name: String |>\n");
        bool duplicate_record = false;
        for (const auto& error : errors) {
            duplicate_record |= error.code == "B3011";
        }
        expect(duplicate_record, "duplicate record diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "record Person <| name: String name: Integer |>\n");
        bool duplicate_field = false;
        for (const auto& error : errors) {
            duplicate_field |= error.code == "B3014";
        }
        expect(duplicate_field, "duplicate record field diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "kind Box<T,T>\n");
        bool duplicate_parameter = false;
        for (const auto& error : errors) {
            duplicate_parameter |= error.code == "B3015";
        }
        expect(duplicate_parameter, "duplicate generic parameter diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "bind value: Missing <- 1\n");
        bool unknown_type = false;
        for (const auto& error : errors) {
            unknown_type |= error.code == "B3005";
        }
        expect(unknown_type, "unknown binding type diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| while 1 <| yield 1 |> |>\n");
        bool invalid_control = false;
        for (const auto& error : errors) {
            invalid_control |= error.code == "B3050" ||
                               error.code == "B3062";
        }
        expect(invalid_control, "invalid control-flow semantics diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| repeat true <| show 1 |> |>\n");
        bool invalid_repeat = false;
        for (const auto& error : errors) {
            invalid_repeat |= error.code == "B3061";
        }
        expect(invalid_repeat, "repeat count requires Integer");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| when 1 <| show 1 |> |>\n");
        bool invalid_when = false;
        for (const auto& error : errors) {
            invalid_when |= error.code == "B3060";
        }
        expect(invalid_when, "when condition requires Boolean");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "use NotAStandardModule\n");
        bool unknown_module = false;
        for (const auto& error : errors) {
            unknown_module |= error.code == "B3003";
        }
        expect(unknown_module, "unknown module import diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "deed bad() -> Integer\n"
            "<| yield \"text\" |>\n");
        bool mismatch = false;
        for (const auto& error : errors) {
            mismatch |= error.code == "B3051";
        }
        expect(mismatch, "yield return type mismatch diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| bind value: Integer <- \"text\" |>\n");
        bool mismatch = false;
        for (const auto& error : errors) {
            mismatch |= error.code == "B3042";
        }
        expect(mismatch, "binding expression type mismatch diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "deed first() -> Integer\n"
            "<| yield 1 |>\n"
            "deed first() -> Integer\n"
            "<| yield 2 |>\n");
        bool duplicate = false;
        for (const auto& error : errors) {
            duplicate |= error.code == "B3021";
        }
        expect(duplicate, "duplicate deed declaration diagnosed");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| bind x: Integer <- 1 bind y: Integer <- x |>\n");
        expect(errors.empty(), "local binding scope sees earlier binding");
    }

    {
        auto [ast, errors] = analyze(
            "module demo\n"
            "main <| when true <| bind x: Integer <- 1 |> show x |>\n");
        bool scope_error = false;
        for (const auto& error : errors) {
            scope_error |= error.code == "B3070";
        }
        expect(scope_error, "binding does not escape its lexical band");
    }

    std::cout << "Semantic failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
