#include "bhasa/ir.hpp"
#include "bhasa/lexer.hpp"
#include "bhasa/parser.hpp"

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

std::pair<std::unique_ptr<bhasa::ModuleDocument>, bhasa::IrModule>
lower_text(const std::string& text) {
    bhasa::SourceText source =
        bhasa::read_source_text("ir.bhasa", text);
    bhasa::Lexer lexer(source);
    bhasa::Parser parser(source, lexer.scan());
    auto ast = parser.parse();
    bhasa::IrLowerer lowerer(source, *ast);
    bhasa::IrModule ir = lowerer.lower();
    return {std::move(ast), std::move(ir)};
}

} // namespace

int main() {
    {
        auto [ast, ir] = lower_text(
            "module sample\n"
            "bind count: Integer <- 2\n"
            "main <| show count + 3 |>\n");
        expect(ir.module_name == "sample", "IR module construction");
        expect(!ir.functions.empty(), "IR main function construction");
        bool arithmetic = false;
        for (const auto& function : ir.functions) {
            for (const auto& block : function.blocks) {
                for (const auto& instruction : block.instructions) {
                    arithmetic |= instruction.opcode ==
                                  bhasa::IrOpcode::Arithmetic;
                }
            }
        }
        expect(arithmetic, "arithmetic lowering");
    }

    {
        auto [ast, ir] = lower_text(
            "module math\n"
            "deed twice(value: Integer) -> Integer\n"
            "<| yield value + value |>\n");
        expect(ir.functions.size() == 1, "deed IR function construction");
        bool parameter = false;
        bool yield_result = false;
        for (const auto& parameter_value : ir.functions[0].parameters) {
            parameter = parameter_value.first == "value" &&
                        parameter_value.second.kind ==
                        bhasa::TypeKind::Integer;
        }
        for (const auto& block : ir.functions[0].blocks) {
            for (const auto& instruction : block.instructions) {
                yield_result |= instruction.opcode ==
                                bhasa::IrOpcode::YieldResult;
            }
        }
        expect(parameter, "deed parameter type preservation");
        expect(yield_result, "deed yield lowering");
    }

    {
        auto [ast, ir] = lower_text(
            "module flow\n"
            "main\n"
            "<|\n"
            "  when true <| show 1 |> otherwise <| show 2 |>\n"
            "|>\n");
        bool branch = false;
        bool jump = false;
        for (const auto& function : ir.functions) {
            for (const auto& block : function.blocks) {
                for (const auto& instruction : block.instructions) {
                    branch |= instruction.opcode ==
                              bhasa::IrOpcode::BranchTest;
                    jump |= instruction.opcode ==
                            bhasa::IrOpcode::Jump;
                }
            }
        }
        expect(branch, "conditional branch lowering");
        expect(jump, "join unconditional branch lowering");
    }

    {
        auto [ast, ir] = lower_text(
            "module loops\n"
            "main <| repeat 3 <| show 1 |> |>\n");
        bool loop_header = false;
        bool loop_jump = false;
        for (const auto& function : ir.functions) {
            for (const auto& block : function.blocks) {
                loop_header |= block.name.find("loop") == 0;
                for (const auto& instruction : block.instructions) {
                    loop_jump |= instruction.opcode ==
                                 bhasa::IrOpcode::Jump;
                }
            }
        }
        expect(loop_header, "loop basic-block lowering");
        expect(loop_jump, "loop back branch lowering");
    }

    {
        auto [ast, ir] = lower_text(
            "module types\n"
            "bind items: Array<Integer> <- [1, 2]\n"
            "main <| show items[0] |>\n");
        bool array_make = false;
        bool array_get = false;
        for (const auto& function : ir.functions) {
            for (const auto& block : function.blocks) {
                for (const auto& instruction : block.instructions) {
                    array_make |= instruction.opcode ==
                                  bhasa::IrOpcode::ArrayMake;
                    array_get |= instruction.opcode ==
                                 bhasa::IrOpcode::ArrayGet;
                }
            }
        }
        expect(array_make, "collection construction lowering");
        expect(array_get, "collection fetch lowering");
    }

    {
        auto [ast, ir] = lower_text(
            "module compare\n"
            "main <| bind equal: Boolean <- 2 == 2 |>\n");
        bool compare = false;
        for (const auto& function : ir.functions) {
            for (const auto& block : function.blocks) {
                for (const auto& instruction : block.instructions) {
                    if (instruction.opcode == bhasa::IrOpcode::Compare &&
                        instruction.operation == "==") {
                        compare = true;
                        expect(instruction.result.type.kind ==
                               bhasa::TypeKind::Boolean,
                               "comparison result type preservation");
                    }
                }
            }
        }
        expect(compare, "comparison lowering");
    }

    {
        auto [ast, ir] = lower_text(
            "module strings\n"
            "deed hello() -> String\n"
            "<| yield \"B\" |>\n");
        bhasa::SourceText source =
            bhasa::read_source_text("ir-invalid.bhasa", "");
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(ir, source);
        expect(errors.empty(), "valid IR verifier");
        std::string printed;
        bhasa::IrLowerer printer(source,
            *ast);
        printer.lower();
        printed = printer.print();
        expect(printed.find("strand module strings") != std::string::npos,
               "IR text printer");
    }

    {
        bhasa::IrModule invalid;
        bhasa::SourceText source =
            bhasa::read_source_text("invalid-ir.bhasa", "");
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(invalid, source);
        expect(errors.size() == 1, "invalid IR module detection");
        expect(errors[0].code == "B5001",
               "invalid IR diagnostic code");
        bhasa::IrModule no_blocks;
        no_blocks.module_name = "invalid";
        bhasa::IrFunction function;
        function.name = "empty";
        no_blocks.functions.push_back(function);
        errors = bhasa::IrVerifier::verify(no_blocks, source);
        expect(errors.size() == 1, "empty IR function detection");
        expect(errors[0].code == "B5003",
               "empty IR function diagnostic code");
    }

    {
        bhasa::SourceText source =
            bhasa::read_source_text("verifier.bhasa", "");
        bhasa::IrModule module;
        module.module_name = "negative";
        bhasa::IrFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Integer");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        bhasa::IrValue undefined{
            bhasa::IrValueKind::Register, "missing", 77,
            bhasa::BType::primitive("Integer")
        };
        block.instructions.push_back({
            bhasa::IrOpcode::YieldResult, "yield", {undefined},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 78,
                bhasa::BType::primitive("Integer")
            },
            block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(module, source);
        bool undefined_register = false;
        for (const auto& error : errors) {
            undefined_register |= error.code == "B5014";
        }
        expect(undefined_register, "undefined register detection");
    }

    {
        bhasa::SourceText source =
            bhasa::read_source_text("verifier.bhasa", "");
        bhasa::IrModule module;
        module.module_name = "negative";
        bhasa::IrFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        bhasa::IrValue first{
            bhasa::IrValueKind::Register, "thread.value", 1,
            bhasa::BType::primitive("Integer")
        };
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal", {},
            first, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::CopyValue, "copy", {first}, first, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 2,
                bhasa::BType::primitive("Void")
            },
            block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(module, source);
        bool duplicate_register = false;
        for (const auto& error : errors) {
            duplicate_register |= error.code == "B5015";
        }
        expect(duplicate_register, "duplicate register detection");
    }

    {
        bhasa::SourceText source =
            bhasa::read_source_text("verifier.bhasa", "");
        bhasa::IrModule module;
        module.module_name = "negative";
        bhasa::IrFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        bhasa::IrValue register_value{
            bhasa::IrValueKind::Register, "thread.value", 1,
            bhasa::BType::primitive("Boolean")
        };
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal", {},
            register_value, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::Jump, "jump",
            {{bhasa::IrValueKind::Constant, "missing", 0,
              bhasa::BType::primitive("String")}},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 2,
                bhasa::BType::primitive("Void")
            },
            block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(module, source);
        bool missing_target = false;
        bool unreachable = false;
        for (const auto& error : errors) {
            missing_target |= error.code == "B5006";
            unreachable |= error.code == "B5023";
        }
        expect(missing_target, "invalid branch target detection");
        expect(!unreachable, "branch target integrity is not falsely unreachable");
    }

    {
        bhasa::SourceText source =
            bhasa::read_source_text("verifier.bhasa", "");
        bhasa::IrModule module;
        module.module_name = "negative";
        bhasa::IrFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        bhasa::IrBlock entry;
        entry.name = "entry";
        entry.span = {0, 1, 1, 1};
        entry.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 1,
                bhasa::BType::primitive("Void")
            },
            entry.span
        });
        bhasa::IrBlock dead;
        dead.name = "dead";
        dead.span = {0, 2, 1, 1};
        dead.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 2,
                bhasa::BType::primitive("Void")
            },
            dead.span
        });
        function.blocks.push_back(entry);
        function.blocks.push_back(dead);
        module.functions.push_back(function);
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(module, source);
        bool unreachable = false;
        for (const auto& error : errors) {
            unreachable |= error.code == "B5023";
        }
        expect(unreachable, "unreachable block detection");
    }

    {
        bhasa::SourceText source =
            bhasa::read_source_text("verifier.bhasa", "");
        bhasa::IrModule module;
        module.module_name = "negative";
        bhasa::IrFunction function;
        function.name = "bad";
        function.parameters.push_back({
            "value", bhasa::BType::primitive("Integer")
        });
        function.result_type = bhasa::BType::primitive("Integer");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        bhasa::IrValue bad_local{
            bhasa::IrValueKind::Local, "missing", 4,
            bhasa::BType::primitive("Integer")
        };
        block.instructions.push_back({
            bhasa::IrOpcode::LocalGet, "read", {bad_local},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 1,
                bhasa::BType::primitive("Integer")
            },
            block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::YieldResult, "yield",
            {{bhasa::IrValueKind::Register, "thread.value", 1,
              bhasa::BType::primitive("Integer")}},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 2,
                bhasa::BType::primitive("Integer")
            },
            block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(module, source);
        bool undefined_local = false;
        for (const auto& error : errors) {
            undefined_local |= error.code == "B5017";
        }
        expect(undefined_local, "undefined local slot detection");
    }

    {
        bhasa::SourceText source =
            bhasa::read_source_text("verifier.bhasa", "");
        bhasa::IrModule module;
        module.module_name = "negative";

        bhasa::IrFunction target;
        target.name = "number";
        target.parameters.push_back({
            "value", bhasa::BType::primitive("Integer")
        });
        target.result_type = bhasa::BType::primitive("Integer");
        bhasa::IrBlock target_entry;
        target_entry.name = "entry";
        target_entry.span = {0, 1, 1, 1};
        target_entry.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 1,
                bhasa::BType::primitive("Void")
            },
            target_entry.span
        });
        target.blocks.push_back(target_entry);

        bhasa::IrFunction caller;
        caller.name = "caller";
        caller.result_type = bhasa::BType::primitive("Void");
        bhasa::IrBlock caller_entry;
        caller_entry.name = "entry";
        caller_entry.span = {0, 2, 1, 1};
        bhasa::IrValue argument{
            bhasa::IrValueKind::Register, "thread.value", 10,
            bhasa::BType::primitive("String")
        };
        caller_entry.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal",
            {{bhasa::IrValueKind::Constant, "bad", 0,
              bhasa::BType::primitive("String")}},
            argument,
            caller_entry.span
        });
        caller_entry.instructions.push_back({
            bhasa::IrOpcode::DeedCall, "number", {argument},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 11,
                bhasa::BType::primitive("Integer")
            },
            caller_entry.span
        });
        caller_entry.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 12,
                bhasa::BType::primitive("Void")
            },
            caller_entry.span
        });
        caller.blocks.push_back(caller_entry);

        module.functions.push_back(target);
        module.functions.push_back(caller);
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(module, source);
        bool bad_argument = false;
        bool undefined_register = false;
        bool bad_target_return = false;
        for (const auto& error : errors) {
            bad_argument |= error.code == "B5020";
            undefined_register |= error.code == "B5014";
            bad_target_return |= error.code == "B5021";
        }
        expect(bad_argument, "invalid deed call argument type detection");
        expect(!undefined_register, "call argument may be declared by malformed register test");
        expect(bad_target_return, "incorrect function return type detection");
    }

    {
        bhasa::SourceText source =
            bhasa::read_source_text("verifier.bhasa", "");
        bhasa::IrModule module;
        module.module_name = "negative";
        bhasa::IrFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Integer");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        block.instructions.push_back({
            bhasa::IrOpcode::Jump, "jump",
            {{bhasa::IrValueKind::Constant, "missing", 0,
              bhasa::BType::primitive("String")}},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 1,
                bhasa::BType::primitive("Void")
            },
            block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::YieldResult, "yield",
            {{bhasa::IrValueKind::Register, "thread.value", 2,
              bhasa::BType::primitive("String")}},
            bhasa::IrValue{
                bhasa::IrValueKind::Register, "thread.value", 3,
                bhasa::BType::primitive("String")
            },
            block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        std::vector<bhasa::Diagnostic> errors =
            bhasa::IrVerifier::verify(module, source);
        bool misplaced = false;
        bool return_mismatch = false;
        for (const auto& error : errors) {
            misplaced |= error.code == "B5013";
            return_mismatch |= error.code == "B5021";
        }
        expect(misplaced, "terminator placement detection");
        expect(return_mismatch, "incorrect yield return type detection");
    }

    std::cout << "IR failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
