#include "bhasa/vm.hpp"
#include "bhasa/bytecode.hpp"
#include "bhasa/ir.hpp"
#include "bhasa/lexer.hpp"
#include "bhasa/parser.hpp"
#include "bhasa/semantic.hpp"
#include "bhasa/types.hpp"

#include <iostream>
#include <filesystem>
#include <string>
#include <utility>

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (condition) std::cout << "PASS " << name << "\n";
    else {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}

bhasa::SourceText source() {
    return bhasa::read_source_text("vm.bbc", "");
}

struct SourceExecution {
    bool succeeded = false;
    std::vector<std::string> output;
    std::string error;
    std::string code;
    bhasa::RuntimeMemorySnapshot memory;
};

void print_source_error(const SourceExecution& execution) {
    if (!execution.succeeded) {
        std::cerr << "source integration diagnostic: "
                  << execution.error << "\n";
    }
}

SourceExecution run_source(const std::string& text) {
    bhasa::SourceText program =
        bhasa::read_source_text("runtime-integration.bhasa", text);
    bhasa::Lexer lexer(program);
    auto tokens = lexer.scan();
    if (!lexer.diagnostics().empty()) {
        return {false, {}, lexer.diagnostics().front().message};
    }

    bhasa::Parser parser(program, std::move(tokens));
    auto ast = parser.parse();
    if (!parser.diagnostics().empty()) {
        return {false, {}, parser.diagnostics().front().message};
    }

    bhasa::SemanticAnalyzer semantics(program, *ast);
    if (!semantics.analyze()) {
        return {false, {}, semantics.diagnostics().front().message};
    }
    bhasa::TypeChecker types(program, *ast);
    if (!types.check()) {
        return {false, {}, types.diagnostics().front().message};
    }

    bhasa::IrLowerer ir_lowerer(program, *ast);
    bhasa::IrModule ir = ir_lowerer.lower();
    auto ir_diagnostics = bhasa::IrVerifier::verify(ir, program);
    if (!ir_diagnostics.empty()) {
        return {false, {}, ir_diagnostics.front().message};
    }

    bhasa::BytecodeLowerer bytecode_lowerer(program, ir);
    bhasa::BbcModule bytecode = bytecode_lowerer.lower();
    if (!bytecode_lowerer.diagnostics().empty()) {
        return {false, {}, bytecode_lowerer.diagnostics().front().message};
    }
    auto bytecode_diagnostics =
        bhasa::BytecodeVerifier::verify(bytecode, program);
    if (!bytecode_diagnostics.empty()) {
        return {false, {}, bytecode_diagnostics.front().message};
    }

    bhasa::Bvm vm(program, std::move(bytecode));
    if (!vm.execute_named("main")) {
        return {false, {}, vm.errors().empty()
                              ? "BVM execution failed without a diagnostic"
                              : vm.errors().front().message,
                vm.errors().empty() ? std::string{} : vm.errors().front().code};
    }
    return {true, vm.output().lines, {}, {}, vm.memory_snapshot()};
}

bhasa::BbcModule arithmetic_module() {
    bhasa::BbcModule module;
    module.module_name = "vm_arithmetic";
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "20"
    });
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "3"
    });
    bhasa::BbcFunction function;
    function.name = "main";
    function.result_type = bhasa::BType::primitive("Integer");
    function.register_count = 3;
    function.local_count = 0;
    function.instructions = {
        {bhasa::BbcOpcode::ConstInteger, 0, 0, 0, 0},
        {bhasa::BbcOpcode::ConstInteger, 1, 1, 0, 0},
        {bhasa::BbcOpcode::Add, 2, 0, 1, 0},
        {bhasa::BbcOpcode::Yield, 2, 0, 0, 0}
    };
    module.functions.push_back(function);
    return module;
}

bhasa::BbcModule comparison_module() {
    bhasa::BbcModule module;
    module.module_name = "vm_comparison";
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "7"
    });
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "8"
    });
    bhasa::BbcFunction function;
    function.name = "main";
    function.result_type = bhasa::BType::primitive("Boolean");
    function.register_count = 3;
    function.local_count = 0;
    function.instructions = {
        {bhasa::BbcOpcode::ConstInteger, 0, 0, 0, 0},
        {bhasa::BbcOpcode::ConstInteger, 1, 1, 0, 0},
        {bhasa::BbcOpcode::Less, 2, 0, 1, 0},
        {bhasa::BbcOpcode::Yield, 2, 0, 0, 0}
    };
    module.functions.push_back(function);
    return module;
}

bhasa::BbcModule branch_module() {
    bhasa::BbcModule module;
    module.module_name = "vm_branch";
    module.constants.push_back({
        bhasa::BbcConstantKind::Boolean, "true"
    });
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "1"
    });
    bhasa::BbcFunction function;
    function.name = "main";
    function.result_type = bhasa::BType::primitive("Integer");
    function.register_count = 3;
    function.local_count = 0;
    function.instructions = {
        {bhasa::BbcOpcode::ConstBoolean, 0, 0, 0, 0},
        {bhasa::BbcOpcode::JumpIf, 0, 2, 3, 0},
        {bhasa::BbcOpcode::ConstInteger, 1, 1, 0, 0},
        {bhasa::BbcOpcode::ConstInteger, 1, 1, 0, 0},
        {bhasa::BbcOpcode::Yield, 1, 0, 0, 0}
    };
    module.functions.push_back(function);
    return module;
}

bhasa::BbcModule string_module() {
    bhasa::BbcModule module;
    module.module_name = "vm_string";
    module.constants.push_back({
        bhasa::BbcConstantKind::String, "Namaste "
    });
    module.constants.push_back({
        bhasa::BbcConstantKind::String, "B"
    });
    bhasa::BbcFunction function;
    function.name = "main";
    function.result_type = bhasa::BType::primitive("String");
    function.register_count = 3;
    function.local_count = 0;
    function.instructions = {
        {bhasa::BbcOpcode::ConstString, 0, 0, 0, 0},
        {bhasa::BbcOpcode::ConstString, 1, 1, 0, 0},
        {bhasa::BbcOpcode::Add, 2, 0, 1, 0},
        {bhasa::BbcOpcode::Yield, 2, 0, 0, 0}
    };
    module.functions.push_back(function);
    return module;
}

bhasa::BbcModule local_module() {
    bhasa::BbcModule module;
    module.module_name = "vm_local";
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "42"
    });
    bhasa::BbcFunction function;
    function.name = "main";
    function.result_type = bhasa::BType::primitive("Integer");
    function.register_count = 2;
    function.local_count = 1;
    function.instructions = {
        {bhasa::BbcOpcode::ConstInteger, 0, 0, 0, 0},
        {bhasa::BbcOpcode::StoreLocal, 0, 0, 0, 0},
        {bhasa::BbcOpcode::LoadLocal, 1, 0, 0, 0},
        {bhasa::BbcOpcode::Yield, 1, 0, 0, 0}
    };
    module.functions.push_back(function);
    return module;
}

bhasa::BbcModule array_module() {
    bhasa::BbcModule module;
    module.module_name = "vm_array";
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "0"
    });
    bhasa::BbcFunction function;
    function.name = "main";
    function.result_type = bhasa::BType::primitive("Integer");
    function.register_count = 4;
    function.local_count = 0;
    function.instructions = {
        {bhasa::BbcOpcode::ConstInteger, 0, 0, 0, 0},
        {bhasa::BbcOpcode::ArrayMake, 1, 2, 0, 0},
        {bhasa::BbcOpcode::ConstInteger, 2, 0, 0, 0},
        {bhasa::BbcOpcode::ArrayGet, 3, 1, 2, 0},
        {bhasa::BbcOpcode::Yield, 3, 0, 0, 0}
    };
    module.functions.push_back(function);
    return module;
}

bhasa::BbcModule call_module() {
    bhasa::BbcModule module;
    module.module_name = "vm_call";
    module.constants.push_back({
        bhasa::BbcConstantKind::Integer, "9"
    });
    bhasa::BbcFunction target;
    target.name = "identity";
    target.result_type = bhasa::BType::primitive("Integer");
    target.parameter_types.push_back(
        bhasa::BType::primitive("Integer"));
    target.register_count = 2;
    target.local_count = 1;
    target.instructions = {
        {bhasa::BbcOpcode::LoadLocal, 1, 0, 0, 0},
        {bhasa::BbcOpcode::Yield, 1, 0, 0, 0}
    };
    bhasa::BbcFunction main;
    main.name = "main";
    main.result_type = bhasa::BType::primitive("Integer");
    main.register_count = 4;
    main.local_count = 0;
    main.instructions = {
        {bhasa::BbcOpcode::ConstInteger, 0, 0, 0, 0},
        {bhasa::BbcOpcode::Move, 1, 0, 0, 0},
        {bhasa::BbcOpcode::CallDeed, 2, 1, 0, 1},
        {bhasa::BbcOpcode::Yield, 2, 0, 0, 0}
    };
    module.functions.push_back(target);
    module.functions.push_back(main);
    return module;
}

} // namespace

int main() {
    {
        bhasa::Bvm vm(source(), arithmetic_module());
        expect(vm.execute_named("main"), "arithmetic VM execution");
        auto value = vm.return_value();
        expect(value && value->kind() == bhasa::VmValueKind::Integer &&
               value->as_integer() == 23,
               "integer arithmetic result");
    }

    {
        bhasa::Bvm vm(source(), comparison_module());
        expect(vm.execute_named("main"), "comparison VM execution");
        auto value = vm.return_value();
        expect(value && value->kind() == bhasa::VmValueKind::Boolean &&
               value->as_boolean(),
               "Boolean comparison result");
    }

    {
        bhasa::Bvm vm(source(), branch_module());
        vm.set_instruction_limit(20);
        expect(vm.execute_named("main"), "branch VM execution");
        auto value = vm.return_value();
        expect(value && value->kind() == bhasa::VmValueKind::Integer,
               "branch result value");
    }

    {
        bhasa::Bvm vm(source(), string_module());
        expect(vm.execute_named("main"), "string VM execution");
        auto value = vm.return_value();
        expect(value && value->kind() == bhasa::VmValueKind::String &&
               value->as_string().bytes() == "Namaste B",
               "string concatenation result");
    }

    {
        bhasa::Bvm vm(source(), local_module());
        expect(vm.execute_named("main"), "local variable VM execution");
        auto value = vm.return_value();
        expect(value && value->kind() == bhasa::VmValueKind::Integer &&
               value->as_integer() == 42,
               "local load/store result");
    }

    {
        bhasa::BbcModule module = array_module();
        module.functions[0].instructions[1].b = 1;
        bhasa::Bvm vm(source(), std::move(module));
        vm.set_instruction_limit(20);
        expect(vm.execute_named("main"), "collection VM execution");
    }

    {
        bhasa::Bvm vm(source(), call_module());
        vm.set_instruction_limit(20);
        expect(vm.execute_named("main"), "function call VM execution");
        auto value = vm.return_value();
        expect(value && value->kind() == bhasa::VmValueKind::Integer &&
               value->as_integer() == 9,
               "function call return result");
    }

    {
        bhasa::BbcModule module = arithmetic_module();
        module.functions[0].instructions[2].b = 99;
        bhasa::Bvm vm(source(), std::move(module));
        expect(!vm.execute_named("main"),
               "invalid register runtime rejection");
        expect(!vm.errors().empty(),
               "runtime register diagnostic");
    }

    {
        bhasa::BbcModule module = arithmetic_module();
        module.functions[0].instructions.push_back({
            bhasa::BbcOpcode::Yield, 2, 0, 0, 0
        });
        bhasa::Bvm vm(source(), std::move(module));
        vm.set_instruction_limit(2);
        expect(!vm.execute_named("main"),
               "instruction execution limit");
        bool limit = false;
        for (const auto& error : vm.errors()) {
            limit |= error.code == "B7004";
        }
        expect(limit, "execution limit diagnostic");
    }

    {
        bhasa::BbcModule module;
        module.module_name = "";
        bhasa::Bvm vm(source(), std::move(module));
        expect(!vm.execute_named("main"),
               "unverified bytecode rejected");
    }

    {
        SourceExecution execution = run_source(
            "module branching\n"
            "main\n"
            "  <|\n"
            "    when true <| show \"selected\" |> "
            "otherwise <| show \"other\" |>\n"
            "    show \"continued\"\n"
            "  |>\n");
        print_source_error(execution);
        expect(execution.succeeded, "source conditional continuation");
        expect(execution.output ==
                   std::vector<std::string>{"selected", "continued"},
               "conditional joins then resumes following statements");
    }

    {
        SourceExecution execution = run_source(
            "module runtime_values\n"
            "record Person <| name: String age: Integer |>\n"
            "bind values: Array<Integer> <- [1, 2]\n"
            "bind person: Person <- Person(\"Asha\", 8)\n"
            "main <|\n"
            "  array_set(values, 1, 9)\n"
            "  show text_slice(\"hello\", 1, 3)\n"
            "  show \"one\\ttwo\"\n"
            "  show values[1]\n"
            "  show person.age\n"
            "|>\n");
        print_source_error(execution);
        expect(execution.succeeded, "source-to-BVM native/value integration");
        expect(execution.output ==
                   std::vector<std::string>{"ell", "one\ttwo", "9", "8"},
               "source string, mutable array and record operations");
        expect(execution.memory.allocations == 2 &&
               execution.memory.live_objects == 0,
               "BVM runtime allocations are tracked and released");
    }

    {
        SourceExecution execution = run_source(
            "module runtime_error\n"
            "bind values: Array<Integer> <- [1]\n"
            "main <| show values[2] |>\n");
        expect(!execution.succeeded && execution.code == "B7016",
               "source runtime bounds error propagates through BVM");
    }

    {
        SourceExecution execution = run_source(
            "module missing_map_key\n"
            "bind values: Map<String, Integer> <- map_new()\n"
            "main <| show values[\"absent\"] |>\n");
        print_source_error(execution);
        expect(!execution.succeeded && execution.code == "R2005",
               "missing map lookup produces a source-located runtime error");
    }

    {
        SourceExecution execution = run_source(
            "module collections\n"
            "bind scores: Map<String, Integer> <- map_new()\n"
            "bind labels: Set<String> <- set_new()\n"
            "main <|\n"
            "  map_set(scores, \"one\", 1)\n"
            "  set_add(labels, \"ready\")\n"
            "  show map_get(scores, \"one\")\n"
            "  for label in labels <| show label |>\n"
            "|>\n");
        print_source_error(execution);
        expect(execution.succeeded, "source map/set native calls");
        expect(execution.output == std::vector<std::string>{"1", "ready"},
               "map lookup and set iteration output");
    }

    {
        SourceExecution execution = run_source(
            "module complete_collections\n"
            "bind values: Array<Integer> <- [1, 2, 2]\n"
            "bind scores: Map<Integer, String> <- map_new()\n"
            "bind labels: Set<Integer> <- set_new()\n"
            "main <|\n"
            "  array_push(values, 3)\n"
            "  array_set(values, 0, 9)\n"
            "  show array_contains(values, 3)\n"
            "  show array_index_of(values, 2)\n"
            "  show array_remove(values, 1)\n"
            "  show values[0]\n"
            "  show array_size(values)\n"
            "  show values == array_copy(values)\n"
            "  map_set(scores, 10, \"ten\")\n"
            "  map_set(scores, 2, \"two\")\n"
            "  show scores[10]\n"
            "  show map_get(scores, 2)\n"
            "  show map_contains(scores, 10)\n"
            "  show map_remove(scores, 10)\n"
            "  show map_copy(scores) == scores\n"
            "  set_add(labels, 3)\n"
            "  set_add(labels, 3)\n"
            "  set_add(labels, 1)\n"
            "  show collection_length(labels)\n"
            "  show set_remove(labels, 3)\n"
            "  show set_contains(labels, 3)\n"
            "  show set_copy(labels) == labels\n"
            "  for key in scores <| show key |>\n"
            "  for key in map_keys(scores) <| show key |>\n"
            "  for item in set_items(labels) <| show item |>\n"
            "  for label in labels <| show label |>\n"
            "|>\n");
        print_source_error(execution);
        expect(execution.succeeded,
               "generic collection APIs execute through source to BVM");
        expect(execution.output == std::vector<std::string>{
                   "true", "1", "2", "9", "3", "true", "ten", "two",
                   "true", "true", "true", "2", "true", "false",
                   "true", "2", "2", "1", "1"},
               "array mutation/search/copy, map indexing/removal, set uniqueness and iteration");
    }

    {
        SourceExecution execution = run_source(
            "module iteration\n"
            "bind values: Array<Integer> <- [2, 3, 4]\n"
            "main\n"
            "  <|\n"
            "    for value in values <| show value |>\n"
            "    show 5\n"
            "  |>\n");
        print_source_error(execution);
        expect(execution.succeeded, "source array iteration");
        expect(execution.output ==
                   std::vector<std::string>{"2", "3", "4", "5"},
               "array loop visits each item then resumes after the loop");
    }

    {
        SourceExecution execution = run_source(
            "module repetition\n"
            "main\n"
            "  <|\n"
            "    repeat 3 <| show \"tick\" |>\n"
            "    show \"finished\"\n"
            "  |>\n");
        print_source_error(execution);
        expect(execution.succeeded, "source repeat execution");
        expect(execution.output ==
                   std::vector<std::string>{
                       "tick", "tick", "tick", "finished"},
               "repeat loop follows targets and resumes after the loop");
    }

    {
        SourceExecution execution = run_source(
            "module while_iteration\n"
            "main\n"
            "  <|\n"
            "    bind counter: Integer <- 0\n"
            "    while counter < 3\n"
            "      <|\n"
            "        bind counter: Integer <- counter + 1\n"
            "        show counter\n"
            "      |>\n"
            "    show 99\n"
            "  |>\n");
        print_source_error(execution);
        expect(execution.succeeded, "source while loop execution");
        expect(execution.output ==
                   std::vector<std::string>{"1", "2", "3", "99"},
               "while condition is reevaluated and execution resumes after loop");
    }

    {
        SourceExecution execution = run_source(
            "module while_initially_false\n"
            "main <| while false <| show 1 |> show 2 |>\n");
        print_source_error(execution);
        expect(execution.succeeded, "source while loop initially false");
        expect(execution.output == std::vector<std::string>{"2"},
               "while initially false skips body and continues after loop");
    }
    {
        SourceExecution execution = run_source(
            "module standard_library\n"
            "use Core\n"
            "use Math\n"
            "use Text\n"
            "use Collections\n"
            "use Random\n"
            "use System\n"
            "use Time\n"
            "use Testing\n"
            "main <|\n"
            "  show math_abs(5)\n"
            "  show text_upper(\"bhasa\")\n"
            "  show text_replace(\"a-b-a\", \"-\", \" \")\n"
            "  show text_join(text_split(\"a,b,c\", \",\"), \"|\")\n"
            "  bind sorted: Array<Integer> <- array_sort([3, 1, 2])\n"
            "  show sorted[0]\n"
            "  show collection_equals(sorted, [1, 2, 3])\n"
            "  show math_pi() > 3.0\n"
            "  show is_finite(2.5)\n"
            "  random_seed(7)\n"
            "  show random_integer(1, 1)\n"
            "  show system_platform()\n"
            "  show time_now() > 0\n"
            "  test_register(\"stdlib source test\")\n"
            "  test_assert(true)\n"
            "  show test_run()\n"
            "|>\n");
        print_source_error(execution);
        expect(execution.succeeded,
               "standard library functions execute through source to BVM");
#if defined(_WIN32)
        const std::string expected_platform = "windows";
#elif defined(__APPLE__)
        const std::string expected_platform = "macos";
#else
        const std::string expected_platform = "linux";
#endif
        expect(execution.output ==
                   std::vector<std::string>{
                       "5", "BHASA", "a b a", "a|b|c", "1",
                       "true", "true", "true", "1", expected_platform,
                       "true", "true"},
               "Core, Math, Text, Collection and System source outputs");
    }

    {
        SourceExecution execution = run_source(
            "module conversion\n"
            "main <|\n"
            "  show to_integer(\"12\")\n"
            "  show to_integer(\"  -42\\t\")\n"
            "  show to_integer(\"+7\")\n"
            "|>\n");
        print_source_error(execution);
        expect(execution.succeeded,
               "String-to-Integer conversion executes through source to BVM");
        expect(execution.output ==
                   std::vector<std::string>{"12", "-42", "7"},
               "source conversion handles positive negative and whitespace strings");
    }

    {
        SourceExecution execution = run_source(
            "module invalid_conversion\n"
            "main <| show to_integer(\"12abc\") |>\n");
        expect(!execution.succeeded && execution.code == "R4001",
               "invalid source String-to-Integer conversion is a runtime diagnostic");
    }

    {
        SourceExecution execution = run_source(
            "module filesystem_time\n"
            "use Filesystem\n"
            "use Time\n"
            "main <|\n"
            "  fs_write(\"stdlib-source.txt\", \"BHASA B\")\n"
            "  show fs_exists(\"stdlib-source.txt\")\n"
            "  show fs_read(\"stdlib-source.txt\")\n"
            "  fs_append(\"stdlib-source.txt\", \" runtime\")\n"
            "  show fs_read(\"stdlib-source.txt\")\n"
            "  show time_format(time_now(), \"%Y\")\n"
            "  show fs_base_name(\"folder/stdlib-source.txt\")\n"
            "  show fs_dir_name(\"folder/stdlib-source.txt\")\n"
            "|>\n");
        print_source_error(execution);
        expect(execution.succeeded,
               "filesystem and time natives execute through source to BVM");
        expect(execution.output.size() == 6 &&
               execution.output[0] == "true" &&
               execution.output[1] == "BHASA B" &&
               execution.output[2] == "BHASA B runtime" &&
               execution.output[4] == "stdlib-source.txt" &&
               execution.output[5] == "folder",
               "filesystem read/write/append/path and time formatting outputs");
        std::error_code remove_error;
        std::filesystem::remove("stdlib-source.txt", remove_error);
    }

    {
        bhasa::BbcModule module = arithmetic_module();
        module.functions[0].instructions[3].opcode =
            bhasa::BbcOpcode::Jump;
        module.functions[0].instructions[3].branch = 999;
        bhasa::Bvm vm(source(), std::move(module));
        expect(!vm.execute_named("main"),
               "invalid jump target is rejected before execution");
        bool verification_rejection = false;
        for (const auto& error : vm.errors()) {
            verification_rejection |=
                error.message.find("unverified bytecode") != std::string::npos;
        }
        expect(verification_rejection,
               "invalid bytecode verification diagnostic");
    }

    std::cout << "VM failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
