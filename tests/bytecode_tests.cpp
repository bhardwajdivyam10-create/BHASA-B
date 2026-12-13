#include "bhasa/bytecode.hpp"
#include "bhasa/ir.hpp"
#include "bhasa/lexer.hpp"
#include "bhasa/parser.hpp"

#include <iostream>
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
lower_ir(const std::string& text) {
    bhasa::SourceText source =
        bhasa::read_source_text("bytecode.bhasa", text);
    bhasa::Lexer lexer(source);
    bhasa::Parser parser(source, lexer.scan());
    auto ast = parser.parse();
    bhasa::IrLowerer lowerer(source, *ast);
    return {std::move(ast), lowerer.lower()};
}

bhasa::IrValue reg(std::size_t id, bhasa::BType type) {
    return {bhasa::IrValueKind::Register, "thread.value", id, type};
}

} // namespace

int main() {
    bhasa::SourceText source =
        bhasa::read_source_text("bytecode.bhasa", "");

    {
        auto [ast, ir] = lower_ir(
            "module math\n"
            "deed twice(value: Integer) -> Integer\n"
            "<| yield value + value |>\n"
            "main <| show twice(4) |>\n");
        bhasa::BytecodeLowerer lowerer(source, ir);
        bhasa::BbcModule bytecode = lowerer.lower();
        expect(!bytecode.functions.empty(), "IR-to-bytecode module lowering");
        expect(bytecode.module_name == "math",
               "bytecode module name preservation");
        bool arithmetic = false;
        bool call = false;
        bool yield = false;
        for (const auto& function : bytecode.functions) {
            for (const auto& instruction : function.instructions) {
                arithmetic |= instruction.opcode == bhasa::BbcOpcode::Add;
                call |= instruction.opcode == bhasa::BbcOpcode::CallDeed;
                yield |= instruction.opcode == bhasa::BbcOpcode::Yield;
            }
        }
        expect(arithmetic, "arithmetic opcode encoding");
        expect(call, "function call opcode encoding");
        expect(yield, "return yield opcode encoding");
        expect(lowerer.diagnostics().empty(),
               "supported IR lowers without diagnostics");
    }

    {
        auto [ast, ir] = lower_ir(
            "module flow\n"
            "main <| when true <| show 1 |> otherwise <| show 2 |> |>\n");
        bhasa::BytecodeLowerer lowerer(source, ir);
        bhasa::BbcModule bytecode = lowerer.lower();
        bool jump_if = false;
        bool jump = false;
        for (const auto& function : bytecode.functions) {
            for (const auto& instruction : function.instructions) {
                jump_if |= instruction.opcode == bhasa::BbcOpcode::JumpIf;
                jump |= instruction.opcode == bhasa::BbcOpcode::Jump;
            }
        }
        expect(jump_if, "conditional branch encoding");
        expect(jump, "unconditional branch encoding");
    }

    {
        auto [ast, ir] = lower_ir(
            "module types\n"
            "bind items: Array<Integer> <- [1, 2]\n"
            "main <| show items[0] |>\n");
        bhasa::BytecodeLowerer lowerer(source, ir);
        bhasa::BbcModule bytecode = lowerer.lower();
        bool array_make = false;
        bool array_get = false;
        for (const auto& function : bytecode.functions) {
            for (const auto& instruction : function.instructions) {
                array_make |= instruction.opcode == bhasa::BbcOpcode::ArrayMake;
                array_get |= instruction.opcode == bhasa::BbcOpcode::ArrayGet;
            }
        }
        expect(array_make, "collection make encoding");
        expect(array_get, "collection get encoding");
    }

    {
        auto [ast, ir] = lower_ir(
            "module compare\n"
            "main <| bind equal: Boolean <- 2 == 2 |>\n");
        bhasa::BytecodeLowerer lowerer(source, ir);
        bhasa::BbcModule bytecode = lowerer.lower();
        bool equal = false;
        for (const auto& function : bytecode.functions) {
            for (const auto& instruction : function.instructions) {
                equal |= instruction.opcode == bhasa::BbcOpcode::Equal;
            }
        }
        expect(equal, "comparison opcode encoding");
    }

    {
        auto [ast, ir] = lower_ir(
            "module roundtrip\n"
            "bind value: Integer <- 7\n"
            "main <| show value |>\n");
        bhasa::BytecodeLowerer lowerer(source, ir);
        bhasa::BbcModule bytecode = lowerer.lower();
        std::string error;
        expect(bhasa::serialize_bbc(bytecode,
                                    "bytecode-roundtrip.bbc", error),
               "BBC serialization");
        bhasa::BbcModule decoded;
        expect(bhasa::deserialize_bbc("bytecode-roundtrip.bbc",
                                      decoded, error),
               "BBC deserialization");
        expect(decoded.module_name == "roundtrip",
               "serialized module name round-trip");
        expect(decoded.functions.size() == bytecode.functions.size(),
               "serialized function count round-trip");
        expect(decoded.constants.size() == bytecode.constants.size(),
               "serialized constant pool round-trip");
        if (!decoded.functions.empty()) {
            expect(decoded.functions[0].instructions.size() ==
                   bytecode.functions[0].instructions.size(),
                   "serialized instruction count round-trip");
        }
    }

    {
        auto [ast, ir] = lower_ir(
            "module disasm\n"
            "main <| show 1 + 2 |>\n");
        bhasa::BytecodeLowerer lowerer(source, ir);
        bhasa::BbcModule bytecode = lowerer.lower();
        std::string text = lowerer.disassemble();
        expect(text.find("BBC 1") != std::string::npos,
               "BBC disassembler header");
        expect(text.find("CONST_I") != std::string::npos ||
               text.find("ADD") != std::string::npos,
               "BBC disassembler opcode text");
        expect(bhasa::disassemble_bbc(bytecode).find("BBC 1") !=
               std::string::npos,
               "standalone BBC disassembly");
    }

    {
        bhasa::BbcModule invalid;
        invalid.module_name = "invalid";
        bhasa::BbcFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        function.register_count = 1;
        function.local_count = 0;
        function.instructions.push_back({
            bhasa::BbcOpcode::ConstInteger, 0, 99, 0, 0
        });
        function.instructions.push_back({
            bhasa::BbcOpcode::Return, 0, 0, 0, 0
        });
        invalid.functions.push_back(function);
        auto diagnostics =
            bhasa::BytecodeVerifier::verify(invalid, source);
        bool invalid_constant = false;
        for (const auto& diagnostic : diagnostics) {
            invalid_constant |= diagnostic.code == "B6105";
        }
        expect(invalid_constant, "invalid constant index detection");
    }

    {
        bhasa::BbcModule invalid;
        invalid.module_name = "invalid";
        bhasa::BbcFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        function.register_count = 1;
        function.local_count = 0;
        function.instructions.push_back({
            bhasa::BbcOpcode::Jump, 0, 0, 0, 77
        });
        invalid.functions.push_back(function);
        auto diagnostics =
            bhasa::BytecodeVerifier::verify(invalid, source);
        bool invalid_branch = false;
        for (const auto& diagnostic : diagnostics) {
            invalid_branch |= diagnostic.code == "B6112";
        }
        expect(invalid_branch, "invalid branch target detection");
    }

    {
        bhasa::BbcModule invalid;
        invalid.module_name = "invalid";
        bhasa::BbcFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        function.register_count = 2;
        function.local_count = 0;
        function.instructions.push_back({
            bhasa::BbcOpcode::CallDeed, 0, 1, 99, 0
        });
        function.instructions.push_back({
            bhasa::BbcOpcode::Halt, 0, 0, 0, 0
        });
        invalid.functions.push_back(function);
        auto diagnostics =
            bhasa::BytecodeVerifier::verify(invalid, source);
        bool invalid_function = false;
        for (const auto& diagnostic : diagnostics) {
            invalid_function |= diagnostic.code == "B6109";
        }
        expect(invalid_function, "invalid function reference detection");
    }

    {
        bhasa::BbcModule invalid;
        invalid.module_name = "invalid";
        bhasa::BbcFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Integer");
        function.register_count = 1;
        function.local_count = 0;
        function.instructions.push_back({
            bhasa::BbcOpcode::Return, 0, 0, 0, 0
        });
        invalid.functions.push_back(function);
        auto diagnostics =
            bhasa::BytecodeVerifier::verify(invalid, source);
        bool invalid_return = false;
        for (const auto& diagnostic : diagnostics) {
            invalid_return |= diagnostic.code == "B6111";
        }
        expect(invalid_return, "incorrect bytecode return detection");
    }

    {
        bhasa::BbcModule invalid;
        invalid.module_name = "invalid";
        bhasa::BbcFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        function.register_count = 2;
        function.local_count = 0;
        function.instructions.push_back({
            bhasa::BbcOpcode::Add, 0, 9, 1, 0
        });
        function.instructions.push_back({
            bhasa::BbcOpcode::Halt, 0, 0, 0, 0
        });
        invalid.functions.push_back(function);
        auto diagnostics =
            bhasa::BytecodeVerifier::verify(invalid, source);
        bool invalid_register = false;
        for (const auto& diagnostic : diagnostics) {
            invalid_register |= diagnostic.code == "B6106";
        }
        expect(invalid_register, "invalid register operand detection");
    }

    {
        bhasa::BbcModule invalid;
        invalid.module_name = "invalid";
        bhasa::BbcFunction function;
        function.name = "bad";
        function.result_type = bhasa::BType::primitive("Void");
        function.register_count = 0;
        function.local_count = 0;
        function.instructions.push_back({
            bhasa::BbcOpcode::ConstInteger, 0, 0, 0, 0
        });
        invalid.functions.push_back(function);
        auto diagnostics =
            bhasa::BytecodeVerifier::verify(invalid, source);
        bool invalid_sequence = false;
        for (const auto& diagnostic : diagnostics) {
            invalid_sequence |=
                diagnostic.code == "B6105" ||
                diagnostic.code == "B6113";
        }
        expect(invalid_sequence, "invalid instruction sequence detected");
    }

    std::cout << "Bytecode failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
