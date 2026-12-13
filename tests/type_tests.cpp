#include "bhasa/lexer.hpp"
#include "bhasa/parser.hpp"
#include "bhasa/semantic.hpp"
#include "bhasa/types.hpp"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (condition) std::cout << "PASS " << name << "\n";
    else {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}

std::pair<std::unique_ptr<bhasa::ModuleDocument>,
          std::vector<bhasa::Diagnostic>>
check_types(const std::string& text) {
    bhasa::SourceText source =
        bhasa::read_source_text("types.bhasa", text);
    bhasa::Lexer lexer(source);
    std::vector<bhasa::Token> tokens = lexer.scan();
    bhasa::Parser parser(source, std::move(tokens));
    auto ast = parser.parse();
    bhasa::SemanticAnalyzer semantic(source, *ast);
    semantic.analyze();
    bhasa::TypeChecker types(source, *ast);
    types.check();
    std::vector<bhasa::Diagnostic> errors = types.diagnostics();
    return {std::move(ast), std::move(errors)};
}

} // namespace

int main() {
    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind count: Integer <- 42\n"
            "fixed decimal: Decimal <- 3.14\n"
            "bind flag: Boolean <- true\n"
            "bind text: String <- \"B\"\n"
            "bind items: Array<Integer> <- [1, 2, 3]\n"
            "deed twice(value: Integer) -> Integer\n"
            "<| yield value + value |>\n"
            "main <| show twice(count) |>\n");
        expect(errors.empty(), "valid primitive and array types");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind value: Integer <- \"text\"\n");
        bool mismatch = false;
        for (const auto& error : errors) mismatch |= error.code == "B4004";
        expect(mismatch, "invalid binding assignment diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <| show true + 1 |>\n");
        bool invalid_operator = false;
        for (const auto& error : errors) invalid_operator |= error.code == "B4024";
        expect(invalid_operator, "invalid arithmetic operator diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "deed add(a: Integer, b: Integer) -> Integer\n"
            "<| yield a + b |>\n"
            "main <| show add(1, \"two\") |>\n");
        bool argument = false;
        for (const auto& error : errors) argument |= error.code == "B4030";
        expect(argument, "invalid function argument type diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "deed bad() -> Integer\n"
            "<| yield \"text\" |>\n");
        bool result = false;
        for (const auto& error : errors) result |= error.code == "B4011";
        expect(result, "invalid deed result type diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind items: Array<Integer> <- [1, \"two\", 3]\n");
        bool array = false;
        for (const auto& error : errors) array |= error.code == "B4018";
        expect(array, "array element type consistency diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "record Person <| name: String age: Integer |>\n"
            "bind person: Person <- none\n"
            "main <| show person.name |>\n");
        bool record_field = false;
        for (const auto& error : errors) {
            record_field |= error.code == "B4004" ||
                            error.code == "B4010";
        }
        expect(record_field, "record field type context diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind value: Maybe<Integer> <- present(7)\n"
            "bind missing: Maybe<String> <- none\n");
        expect(errors.empty(), "optional present and none types");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind value: Missing <- 1\n");
        bool undefined = false;
        for (const auto& error : errors) undefined |= error.code == "B4002";
        expect(undefined, "undefined type diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "deed identity(value: Integer) -> Integer\n"
            "<| yield value |>\n"
            "bind inferred <- identity(8)\n");
        bool no_error = true;
        for (const auto& error : errors) {
            no_error &= error.code == "B4004";
        }
        expect(no_error, "top-level bind type inference");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <| show !1 |>\n");
        bool unary = false;
        for (const auto& error : errors) unary |= error.code == "B4020";
        expect(unary, "invalid logical negation diagnosed");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <| repeat true <| show 1 |> |>\n");
        bool repeat = false;
        for (const auto& error : errors) repeat |= error.code == "B4014";
        expect(repeat, "repeat count type validation");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <| while 1 <| show 1 |> |>\n");
        bool loop = false;
        for (const auto& error : errors) loop |= error.code == "B4015";
        expect(loop, "while condition type validation");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <| for item in [1, 2]\n"
            "<| show item |> |>\n");
        expect(errors.empty(), "typed collection iteration");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <| bind items: Array<Integer> <- [1, 2]\n"
            "show items[true] |> \n");
        bool index = false;
        for (const auto& error : errors) index |= error.code == "B4031";
        expect(index, "array index type validation");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "kind Box<T>\n"
            "bind value: Integer <- 1\n");
        bool kind = true;
        for (const auto& error : errors) kind = false;
        expect(kind, "generic kind type representation");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "record Person <| name: String age: Integer |>\n"
            "bind person: Maybe<Person> <- none\n");
        bool optional_nominal = false;
        for (const auto& error : errors) optional_nominal |=
            error.code == "B4004";
        expect(!optional_nominal, "none only optional compatibility");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind value: Integer <- 1\n"
            "bind copy: Decimal <- value\n");
        bool no_conversion = false;
        for (const auto& error : errors) no_conversion |=
            error.code == "B4004";
        expect(no_conversion, "integer to decimal conversion rejected");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind left: Integer <- 1\n"
            "bind right: Integer <- 2\n"
            "bind equal: Boolean <- left == right\n");
        expect(errors.empty(), "compatible equality inference");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind value: Maybe<Integer> <- present(7)\n"
            "bind second: Maybe<Integer> <- value\n");
        expect(errors.empty(), "optional compatibility");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind labels: Map<Integer, String> <- map_new()\n"
            "bind seen: Set<Integer> <- set_new()\n"
            "bind values: Array<Integer> <- [1, 2]\n"
            "main <|\n"
            "  map_set(labels, 1, \"one\")\n"
            "  set_add(seen, 1)\n"
            "  bind removed: Integer <- array_remove(values, 0)\n"
            "  bind found: String <- labels[1]\n"
            "  bind same: Boolean <- values == array_copy(values)\n"
            "|>\n");
        expect(errors.empty(),
               "generic collection APIs and map indexing are type checked");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind labels: Map<Integer, String> <- map_new()\n"
            "bind seen: Set<Integer> <- set_new()\n"
            "main <|\n"
            "  map_set(labels, \"wrong\", \"value\")\n"
            "  set_add(seen, \"wrong\")\n"
            "  show labels[\"wrong\"]\n"
            "|>\n");
        bool mismatch = false;
        for (const auto& error : errors) {
            mismatch |= error.code == "B4036" ||
                        error.code == "B4041";
        }
        expect(mismatch,
               "map keys and set items reject incompatible static types");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind invalid: Map<Array<Integer>, String> <- map_new()\n");
        bool unhashable = false;
        for (const auto& error : errors) {
            unhashable |= error.code == "B4042";
        }
        expect(unhashable,
               "collection keys must have a supported hashable type");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "bind labels <- map_new()\n"
            "bind items <- set_new()\n"
            "bind values <- []\n"
            "main <|\n"
            "  map_set(labels, 1, \"one\")\n"
            "  set_add(items, 1)\n"
            "  array_push(values, 1)\n"
            "|>\n");
        bool missing_annotation = false;
        for (const auto& error : errors) {
            missing_annotation |= error.code == "B4043";
        }
        expect(missing_annotation,
               "untyped empty collections cannot bypass type checking");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <|\n"
            "  show math_sqrt(9.0)\n"
            "  show text_upper(\"bhasa\")\n"
            "  bind sorted: Array<Integer> <- array_sort([3, 1, 2])\n"
            "  show fs_exists(\"README.md\")\n"
            "  show random_integer(1, 5)\n"
            "  show system_platform()\n"
            "  test_assert(true)\n"
            "|>\n");
        expect(errors.empty(), "standard library native signatures type check");
    }

    {
        auto [ast, errors] = check_types(
            "module demo\n"
            "main <| show math_sqrt(true) |>\n");
        bool invalid = false;
        for (const auto& error : errors) {
            invalid |= error.code == "B4036";
        }
        expect(invalid, "invalid standard library arguments are diagnosed");
    }

    std::cout << "Type failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
