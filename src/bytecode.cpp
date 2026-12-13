#include "bhasa/bytecode.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace bhasa {

namespace {

std::uint32_t register_index(std::unordered_map<std::size_t, std::uint32_t>& map,
                             std::size_t id) {
    auto found = map.find(id);
    if (found != map.end()) return found->second;
    std::uint32_t index = static_cast<std::uint32_t>(map.size());
    map[id] = index;
    return index;
}

void write_u16(std::ostream& output, std::uint16_t value) {
    output.put(static_cast<char>(value & 0xff));
    output.put(static_cast<char>((value >> 8) & 0xff));
}

void write_u32(std::ostream& output, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        output.put(static_cast<char>((value >> (i * 8)) & 0xff));
    }
}

void write_i32(std::ostream& output, std::int32_t value) {
    write_u32(output, static_cast<std::uint32_t>(value));
}

void write_string(std::ostream& output, const std::string& value) {
    write_u32(output, static_cast<std::uint32_t>(value.size()));
    output.write(value.data(), static_cast<std::streamsize>(value.size()));
}

bool read_u16(std::istream& input, std::uint16_t& value) {
    unsigned char bytes[2];
    input.read(reinterpret_cast<char*>(bytes), 2);
    if (!input) return false;
    value = static_cast<std::uint16_t>(bytes[0] |
                                       (static_cast<std::uint16_t>(bytes[1]) << 8));
    return true;
}

bool read_u32(std::istream& input, std::uint32_t& value) {
    unsigned char bytes[4];
    input.read(reinterpret_cast<char*>(bytes), 4);
    if (!input) return false;
    value = static_cast<std::uint32_t>(bytes[0]) |
            (static_cast<std::uint32_t>(bytes[1]) << 8) |
            (static_cast<std::uint32_t>(bytes[2]) << 16) |
            (static_cast<std::uint32_t>(bytes[3]) << 24);
    return true;
}

bool read_i32(std::istream& input, std::int32_t& value) {
    std::uint32_t raw = 0;
    if (!read_u32(input, raw)) return false;
    value = static_cast<std::int32_t>(raw);
    return true;
}

bool read_string(std::istream& input, std::string& value) {
    std::uint32_t size = 0;
    if (!read_u32(input, size) || size > 16 * 1024 * 1024) return false;
    value.resize(size);
    if (size == 0) return true;
    input.read(value.data(), static_cast<std::streamsize>(size));
    return static_cast<bool>(input);
}

std::uint32_t type_tag(const BType& type) {
    switch (type.kind) {
        case TypeKind::Integer: return 1;
        case TypeKind::Decimal: return 2;
        case TypeKind::Boolean: return 3;
        case TypeKind::Character: return 4;
        case TypeKind::String: return 5;
        case TypeKind::Array: return 6;
        case TypeKind::Record: return 7;
        case TypeKind::Kind: return 8;
        case TypeKind::Function: return 9;
        case TypeKind::Optional: return 10;
        case TypeKind::Void: return 11;
        case TypeKind::None: return 12;
        default: return 0;
    }
}

void write_type(std::ostream& output, const BType& type) {
    write_u32(output, type_tag(type));
    write_string(output, type.name);
    write_u32(output, static_cast<std::uint32_t>(type.arguments.size()));
    for (const auto& argument : type.arguments) write_type(output, argument);
}

bool read_type(std::istream& input, BType& type) {
    std::uint32_t tag = 0;
    if (!read_u32(input, tag)) return false;
    if (!read_string(input, type.name)) return false;
    std::uint32_t argument_count = 0;
    if (!read_u32(input, argument_count) || argument_count > 1024) return false;
    switch (tag) {
        case 1: type.kind = TypeKind::Integer; break;
        case 2: type.kind = TypeKind::Decimal; break;
        case 3: type.kind = TypeKind::Boolean; break;
        case 4: type.kind = TypeKind::Character; break;
        case 5: type.kind = TypeKind::String; break;
        case 6: type.kind = TypeKind::Array; break;
        case 7: type.kind = TypeKind::Record; break;
        case 8: type.kind = TypeKind::Kind; break;
        case 9: type.kind = TypeKind::Function; break;
        case 10: type.kind = TypeKind::Optional; break;
        case 11: type.kind = TypeKind::Void; break;
        case 12: type.kind = TypeKind::None; break;
        default: type.kind = TypeKind::Unknown; break;
    }
    for (std::uint32_t i = 0; i < argument_count; ++i) {
        BType argument;
        if (!read_type(input, argument)) return false;
        type.arguments.push_back(std::move(argument));
    }
    return true;
}

bool arithmetic_opcode(const std::string& operation, BbcOpcode& opcode) {
    if (operation == "+") opcode = BbcOpcode::Add;
    else if (operation == "-") opcode = BbcOpcode::Subtract;
    else if (operation == "*") opcode = BbcOpcode::Multiply;
    else if (operation == "/") opcode = BbcOpcode::Divide;
    else if (operation == "%") opcode = BbcOpcode::Modulo;
    else return false;
    return true;
}

bool comparison_opcode(const std::string& operation, BbcOpcode& opcode) {
    if (operation == "==") opcode = BbcOpcode::Equal;
    else if (operation == "!=") opcode = BbcOpcode::NotEqual;
    else if (operation == "<") opcode = BbcOpcode::Less;
    else if (operation == "<=") opcode = BbcOpcode::LessEqual;
    else if (operation == ">") opcode = BbcOpcode::Greater;
    else if (operation == ">=") opcode = BbcOpcode::GreaterEqual;
    else if (operation == "&&") opcode = BbcOpcode::LogicalAnd;
    else if (operation == "||") opcode = BbcOpcode::LogicalOr;
    else return false;
    return true;
}

} // namespace

BytecodeLowerer::BytecodeLowerer(SourceText source, const IrModule& ir)
    : source_(std::move(source)), ir_(ir) {}

void BytecodeLowerer::error(const SourceSpan& span, const std::string& code,
                            const std::string& message) {
    diagnostics_.push_back({
        Severity::Error, "bytecode", code, message, source_.path,
        span.line, span.column, span.length == 0 ? 1 : span.length
    });
}

std::uint32_t BytecodeLowerer::add_constant(const BbcConstant& constant) {
    for (std::uint32_t i = 0; i < bytecode_.constants.size(); ++i) {
        const BbcConstant& existing = bytecode_.constants[i];
        if (existing.kind == constant.kind && existing.text == constant.text) {
            return i;
        }
    }
    bytecode_.constants.push_back(constant);
    return static_cast<std::uint32_t>(bytecode_.constants.size() - 1);
}

BbcModule BytecodeLowerer::lower() {
    bytecode_.module_name = ir_.module_name;

    std::unordered_map<std::string, std::uint32_t> function_indexes;
    for (std::size_t i = 0; i < ir_.functions.size(); ++i) {
        function_indexes[ir_.functions[i].name] =
            static_cast<std::uint32_t>(i);
    }

    for (const auto& ir_function : ir_.functions) {
        BbcFunction function;
        function.name = ir_function.name;
        function.result_type = ir_function.result_type;
        for (const auto& parameter : ir_function.parameters) {
            function.parameter_types.push_back(parameter.second);
        }

        std::unordered_map<std::size_t, std::uint32_t> registers;
        std::unordered_map<std::string, std::uint32_t> locals;
        std::uint32_t local_index = 0;
        for (const auto& parameter : ir_function.parameters) {
            if (locals.find(parameter.first) == locals.end()) {
                locals[parameter.first] = local_index++;
            }
        }

        std::size_t register_count = 0;
        for (const auto& block : ir_function.blocks) {
            for (const auto& instruction : block.instructions) {
                if (instruction.result.kind == IrValueKind::Register) {
                    register_index(registers, instruction.result.id);
                }
                for (const auto& operand : instruction.operands) {
                    if (operand.kind == IrValueKind::Register) {
                        register_index(registers, operand.id);
                    }
                }
            }
        }
        register_count = registers.size();
        function.register_count = static_cast<std::uint32_t>(register_count);
        std::uint32_t register_limit =
            static_cast<std::uint32_t>(register_count);

        auto materialize_operand =
            [&](const IrValue& operand) -> std::uint32_t {
                if (operand.kind == IrValueKind::Register) {
                    return register_index(registers, operand.id);
                }
                if (operand.kind == IrValueKind::Constant) {
                    BbcConstantKind kind = BbcConstantKind::Integer;
                    if (operand.type.kind == TypeKind::Decimal) {
                        kind = BbcConstantKind::Decimal;
                    } else if (operand.type.kind == TypeKind::Boolean) {
                        kind = BbcConstantKind::Boolean;
                    } else if (operand.type.kind == TypeKind::String) {
                        kind = BbcConstantKind::String;
                    }
                    std::uint32_t constant = add_constant({
                        kind, operand.text
                    });
                    BbcOpcode opcode = kind == BbcConstantKind::Decimal
                        ? BbcOpcode::ConstDecimal
                        : kind == BbcConstantKind::Boolean
                            ? BbcOpcode::ConstBoolean
                            : kind == BbcConstantKind::String
                                ? BbcOpcode::ConstString
                                : BbcOpcode::ConstInteger;
                    std::uint32_t destination = register_limit++;
                    function.instructions.push_back({
                        opcode, destination, constant, 0, 0
                    });
                    return destination;
                }
                return 0xffffffffu;
            };

        std::unordered_map<std::string, std::uint32_t> block_offsets;
        struct PendingBranch {
            std::size_t instruction_index;
            std::string true_target;
            std::string false_target;
            SourceSpan span;
            bool conditional;
        };
        std::vector<PendingBranch> pending_branches;
        auto emit_native_call =
            [&](std::uint32_t destination, RuntimeNativeId native_id,
                const std::vector<IrValue>& arguments) {
                std::uint32_t first_argument = 0;
                if (!arguments.empty()) {
                    std::vector<std::uint32_t> sources;
                    sources.reserve(arguments.size());
                    for (const IrValue& argument : arguments) {
                        sources.push_back(materialize_operand(argument));
                    }
                    first_argument = register_limit;
                    for (const std::uint32_t source : sources) {
                        const std::uint32_t argument_register = register_limit++;
                        function.instructions.push_back({
                            BbcOpcode::Move, argument_register, source, 0, 0
                        });
                    }
                }
                function.instructions.push_back({
                    BbcOpcode::CallNative, destination,
                    static_cast<std::uint32_t>(arguments.size()),
                    static_cast<std::uint32_t>(native_id),
                    static_cast<std::int32_t>(first_argument)
                });
            };

        for (const auto& block : ir_function.blocks) {
            block_offsets[block.name] =
                static_cast<std::uint32_t>(function.instructions.size());
            for (const auto& instruction : block.instructions) {
                BbcSourceMap source_map;
                source_map.instruction_index =
                    static_cast<std::size_t>(function.instructions.size());
                source_map.span = instruction.span;
                bytecode_.source_map.push_back(source_map);

                switch (instruction.opcode) {
                    case IrOpcode::MarkConst: {
                        std::uint32_t destination =
                            instruction.result.kind == IrValueKind::Register
                                ? register_index(registers, instruction.result.id)
                                : 0;
                        BbcConstantKind kind = BbcConstantKind::Integer;
                        if (instruction.operands.empty()) {
                            error(instruction.span, "B6001",
                                  "mark.const has no constant operand");
                            break;
                        }
                        const IrValue& value = instruction.operands[0];
                        if (value.type.kind == TypeKind::Decimal) {
                            kind = BbcConstantKind::Decimal;
                        } else if (value.type.kind == TypeKind::Boolean) {
                            kind = BbcConstantKind::Boolean;
                        } else if (value.type.kind == TypeKind::String) {
                            kind = BbcConstantKind::String;
                        }
                        std::uint32_t constant = add_constant({
                            kind, value.text
                        });
                        BbcOpcode opcode = kind == BbcConstantKind::Decimal
                            ? BbcOpcode::ConstDecimal
                            : kind == BbcConstantKind::Boolean
                                ? BbcOpcode::ConstBoolean
                                : kind == BbcConstantKind::String
                                    ? BbcOpcode::ConstString
                                    : BbcOpcode::ConstInteger;
                        function.instructions.push_back({
                            opcode, destination, constant, 0, 0
                        });
                        break;
                    }
                    case IrOpcode::CopyValue:
                        if (instruction.operands.size() == 1 &&
                            instruction.result.kind == IrValueKind::Register) {
                            std::uint32_t source =
                                materialize_operand(instruction.operands[0]);
                            function.instructions.push_back({
                                BbcOpcode::Move,
                                register_index(registers, instruction.result.id),
                                source,
                                0, 0
                            });
                        } else {
                            error(instruction.span, "B6002",
                                  "copy.value requires register operands");
                        }
                        break;
                    case IrOpcode::Arithmetic: {
                        BbcOpcode opcode;
                        if (!arithmetic_opcode(instruction.operation, opcode)) {
                            error(instruction.span, "B6003",
                                  "unsupported arithmetic operation '" +
                                  instruction.operation + "'");
                            break;
                        }
                        if (instruction.operands.size() != 2) {
                            error(instruction.span, "B6004",
                                  "arithmetic instruction requires two operands");
                            break;
                        }
                        function.instructions.push_back({
                            opcode,
                            register_index(registers, instruction.result.id),
                            materialize_operand(instruction.operands[0]),
                            materialize_operand(instruction.operands[1]),
                            0
                        });
                        break;
                    }
                    case IrOpcode::Compare: {
                        BbcOpcode opcode;
                        if (!comparison_opcode(instruction.operation, opcode)) {
                            error(instruction.span, "B6005",
                                  "unsupported comparison operation '" +
                                  instruction.operation + "'");
                            break;
                        }
                        if (instruction.operands.size() != 2) {
                            error(instruction.span, "B6006",
                                  "comparison instruction requires two operands");
                            break;
                        }
                        function.instructions.push_back({
                            opcode,
                            register_index(registers, instruction.result.id),
                            materialize_operand(instruction.operands[0]),
                            materialize_operand(instruction.operands[1]),
                            0
                        });
                        break;
                    }
                    case IrOpcode::LocalPut:
                        if (instruction.operands.size() == 1 &&
                            instruction.result.kind == IrValueKind::Local) {
                            if (locals.find(instruction.result.text) == locals.end()) {
                                locals[instruction.result.text] = local_index++;
                            }
                            function.instructions.push_back({
                                BbcOpcode::StoreLocal,
                                locals[instruction.result.text],
                                materialize_operand(instruction.operands[0]),
                                0, 0
                            });
                        } else {
                            error(instruction.span, "B6007",
                                  "thread.put requires a local and register");
                        }
                        break;
                    case IrOpcode::LocalGet:
                        if (instruction.operands.size() == 1 &&
                            instruction.operands[0].kind == IrValueKind::Local &&
                            instruction.result.kind == IrValueKind::Register) {
                            if (locals.find(instruction.operands[0].text) == locals.end()) {
                                locals[instruction.operands[0].text] = local_index++;
                            }
                            function.instructions.push_back({
                                BbcOpcode::LoadLocal,
                                register_index(registers, instruction.result.id),
                                locals[instruction.operands[0].text],
                                0, 0
                            });
                        } else {
                            error(instruction.span, "B6008",
                                  "thread.get requires a local and register");
                        }
                        break;
                    case IrOpcode::ArrayMake:
                        if (instruction.result.kind == IrValueKind::Register) {
                            const std::uint32_t destination =
                                register_index(registers, instruction.result.id);
                            function.instructions.push_back({
                                BbcOpcode::ArrayMake,
                                destination,
                                static_cast<std::uint32_t>(instruction.operands.size()),
                                0, 0
                            });
                            for (std::size_t element_index = 0;
                                 element_index < instruction.operands.size();
                                 ++element_index) {
                                const IrValue index_value{
                                    IrValueKind::Constant,
                                    std::to_string(element_index), 0,
                                    BType::primitive("Integer")
                                };
                                const std::uint32_t index_register =
                                    materialize_operand(index_value);
                                const std::uint32_t value_register =
                                    materialize_operand(
                                        instruction.operands[element_index]);
                                function.instructions.push_back({
                                    BbcOpcode::ArraySet, destination,
                                    index_register, value_register, 0
                                });
                            }
                        } else {
                            error(instruction.span, "B6009",
                                  "array.weave requires a register result");
                        }
                        break;
                    case IrOpcode::ArrayGet:
                        if (instruction.operands.size() == 2 &&
                            instruction.result.kind == IrValueKind::Register) {
                            function.instructions.push_back({
                                BbcOpcode::ArrayGet,
                                register_index(registers, instruction.result.id),
                                materialize_operand(instruction.operands[0]),
                                materialize_operand(instruction.operands[1]),
                                0
                            });
                        } else {
                            error(instruction.span, "B6010",
                                  "array.fetch requires array and index registers");
                        }
                        break;
                    case IrOpcode::ArraySet:
                        if (instruction.operands.size() == 3) {
                            function.instructions.push_back({
                                BbcOpcode::ArraySet,
                                materialize_operand(instruction.operands[0]),
                                materialize_operand(instruction.operands[1]),
                                materialize_operand(instruction.operands[2]),
                                0
                            });
                        } else {
                            error(instruction.span, "B6011",
                                  "array.place requires array, index and value");
                        }
                        break;
                    case IrOpcode::DeedCall:
                        if (instruction.result.kind == IrValueKind::Register) {
                            const std::uint32_t destination =
                                register_index(registers, instruction.result.id);
                            if (instruction.operation == "@show" &&
                                instruction.operands.size() == 1) {
                                emit_native_call(destination, RuntimeNativeId::Show,
                                                 instruction.operands);
                            } else if (instruction.operation == "@record_get" &&
                                       instruction.operands.size() == 2) {
                                emit_native_call(destination, RuntimeNativeId::RecordGet,
                                                 instruction.operands);
                            } else if (instruction.operation == "@map_get" &&
                                       instruction.operands.size() == 2) {
                                emit_native_call(destination, RuntimeNativeId::MapGet,
                                                instruction.operands);
                            } else if (instruction.operation.rfind(
                                           "@record_make:", 0) == 0) {
                                IrValue descriptor{
                                    IrValueKind::Constant,
                                    instruction.operation.substr(13), 0,
                                    BType::primitive("String")
                                };
                                std::vector<IrValue> arguments{descriptor};
                                arguments.insert(arguments.end(),
                                                 instruction.operands.begin(),
                                                 instruction.operands.end());
                                emit_native_call(destination,
                                                 RuntimeNativeId::RecordMake,
                                                 arguments);
                            } else if (const auto native =
                                           runtime_native_id(instruction.operation)) {
                                emit_native_call(destination, *native,
                                                 instruction.operands);
                            } else {
                                auto function_found =
                                    function_indexes.find(instruction.operation);
                                if (function_found == function_indexes.end()) {
                                    error(instruction.span, "B6012",
                                          "unknown deed or native call '" +
                                          instruction.operation + "'");
                                    break;
                                }
                                std::uint32_t first_argument = 0;
                                if (!instruction.operands.empty()) {
                                    std::vector<std::uint32_t> sources;
                                    sources.reserve(instruction.operands.size());
                                    for (const IrValue& argument :
                                         instruction.operands) {
                                        sources.push_back(
                                            materialize_operand(argument));
                                    }
                                    first_argument = register_limit;
                                    for (const std::uint32_t source : sources) {
                                        const std::uint32_t destination_register =
                                            register_limit++;
                                        function.instructions.push_back({
                                            BbcOpcode::Move,
                                            destination_register, source, 0, 0
                                        });
                                    }
                                }
                                function.instructions.push_back({
                                    BbcOpcode::CallDeed,
                                    destination,
                                    static_cast<std::uint32_t>(
                                        instruction.operands.size()),
                                    function_found->second,
                                    static_cast<std::int32_t>(first_argument)
                                });
                            }
                        } else {
                            error(instruction.span, "B6013",
                                  "deed.invoke requires a register result");
                        }
                        break;
                    case IrOpcode::YieldResult:
                        if (instruction.operands.size() == 1) {
                            function.instructions.push_back({
                                BbcOpcode::Yield,
                                materialize_operand(instruction.operands[0]),
                                0, 0, 0
                            });
                        } else {
                            error(instruction.span, "B6014",
                                  "deed.yield requires a register value");
                        }
                        break;
                    case IrOpcode::ReturnVoid:
                        function.instructions.push_back({
                            BbcOpcode::Return, 0, 0, 0, 0
                        });
                        break;
                    case IrOpcode::Jump:
                        if (instruction.operands.size() == 1 &&
                            instruction.operands[0].kind == IrValueKind::Constant) {
                            const std::size_t jump_index =
                                function.instructions.size();
                            function.instructions.push_back({
                                BbcOpcode::Jump, 0, 0, 0, 0
                            });
                            pending_branches.push_back({
                                jump_index, instruction.operands[0].text, {},
                                instruction.span, false
                            });
                        } else {
                            error(instruction.span, "B6016",
                                  "band.jump requires one block target");
                        }
                        break;
                    case IrOpcode::BranchTest:
                        if (instruction.operands.size() == 3 &&
                            instruction.operands[1].kind == IrValueKind::Constant &&
                            instruction.operands[2].kind == IrValueKind::Constant) {
                            if (instruction.operands[0].kind ==
                                IrValueKind::Constant) {
                                const std::string& condition =
                                    instruction.operands[0].text;
                                bool true_value =
                                    condition == "true" || condition != "0" &&
                                    condition != "false";
                                const std::string target =
                                    true_value ? instruction.operands[1].text
                                               : instruction.operands[2].text;
                                const std::size_t jump_index =
                                    function.instructions.size();
                                function.instructions.push_back({
                                    BbcOpcode::Jump, 0, 0, 0, 0
                                });
                                pending_branches.push_back({
                                    jump_index, target, {}, instruction.span, false
                                });
                                break;
                            }
                            const std::size_t branch_index =
                                function.instructions.size();
                            function.instructions.push_back({
                                BbcOpcode::JumpIf,
                                register_index(registers, instruction.operands[0].id),
                                0, 0,
                                0
                            });
                            pending_branches.push_back({
                                branch_index, instruction.operands[1].text,
                                instruction.operands[2].text,
                                instruction.span, true
                            });
                        } else {
                            error(instruction.span, "B6018",
                                  "branch.test requires condition and two block targets");
                        }
                        break;
                    case IrOpcode::Label:
                        error(instruction.span, "B6019",
                              "band.label is not supported in BBC 1");
                        break;
                    case IrOpcode::ThrowMark:
                        error(instruction.span, "B6020",
                              "error.mark is not supported in BBC 1");
                        break;
                }
            }
        }
        for (const PendingBranch& pending : pending_branches) {
            const auto true_target = block_offsets.find(pending.true_target);
            if (true_target == block_offsets.end()) {
                error(pending.span, "B6015",
                      "branch targets missing block '" + pending.true_target + "'");
                continue;
            }
            BbcInstruction& instruction =
                function.instructions[pending.instruction_index];
            if (pending.conditional) {
                const auto false_target =
                    block_offsets.find(pending.false_target);
                if (false_target == block_offsets.end()) {
                    error(pending.span, "B6017",
                          "branch targets missing block '" +
                          pending.false_target + "'");
                    continue;
                }
                instruction.b = true_target->second;
                instruction.c = false_target->second;
            } else {
                instruction.branch =
                    static_cast<std::int32_t>(true_target->second);
            }
        }
        if (!ir_function.blocks.empty() && !block_offsets.empty()) {
            const bool terminated =
                !function.instructions.empty() &&
                (function.instructions.back().opcode == BbcOpcode::Return ||
                 function.instructions.back().opcode == BbcOpcode::Yield ||
                 function.instructions.back().opcode == BbcOpcode::Jump ||
                 function.instructions.back().opcode == BbcOpcode::JumpIf);
            if (!terminated && ir_function.result_type.kind == TypeKind::Void) {
                function.instructions.push_back({
                    BbcOpcode::Halt, 0, 0, 0, 0
                });
            }
        }
        function.register_count =
            std::max(function.register_count, register_limit);
        function.local_count = local_index;
        bytecode_.functions.push_back(std::move(function));
    }

    return bytecode_;
}

const char* bbc_opcode_name(BbcOpcode opcode) {
    switch (opcode) {
        case BbcOpcode::ConstInteger: return "CONST_I";
        case BbcOpcode::ConstDecimal: return "CONST_D";
        case BbcOpcode::ConstString: return "CONST_S";
        case BbcOpcode::ConstBoolean: return "CONST_B";
        case BbcOpcode::Move: return "MOVE";
        case BbcOpcode::Add: return "ADD";
        case BbcOpcode::Subtract: return "SUB";
        case BbcOpcode::Multiply: return "MUL";
        case BbcOpcode::Divide: return "DIV";
        case BbcOpcode::Modulo: return "MOD";
        case BbcOpcode::Equal: return "EQ";
        case BbcOpcode::NotEqual: return "NE";
        case BbcOpcode::Less: return "LT";
        case BbcOpcode::LessEqual: return "LE";
        case BbcOpcode::Greater: return "GT";
        case BbcOpcode::GreaterEqual: return "GE";
        case BbcOpcode::LogicalAnd: return "AND";
        case BbcOpcode::LogicalOr: return "OR";
        case BbcOpcode::LoadLocal: return "LOCAL_LOAD";
        case BbcOpcode::StoreLocal: return "LOCAL_STORE";
        case BbcOpcode::ArrayMake: return "ARRAY_MAKE";
        case BbcOpcode::ArrayGet: return "ARRAY_GET";
        case BbcOpcode::ArraySet: return "ARRAY_SET";
        case BbcOpcode::CallDeed: return "CALL_DEED";
        case BbcOpcode::CallNative: return "CALL_NATIVE";
        case BbcOpcode::Yield: return "YIELD";
        case BbcOpcode::Return: return "RETURN";
        case BbcOpcode::Jump: return "JUMP";
        case BbcOpcode::JumpIf: return "JUMP_IF";
        case BbcOpcode::Halt: return "HALT";
        default: return "INVALID";
    }
}

std::string BytecodeLowerer::disassemble() const {
    std::ostringstream output;
    output << "BBC " << BbcModule::format_version
           << " module " << bytecode_.module_name << "\n";
    output << "constants " << bytecode_.constants.size() << "\n";
    for (std::size_t i = 0; i < bytecode_.constants.size(); ++i) {
        output << "  c" << i << " ";
        switch (bytecode_.constants[i].kind) {
            case BbcConstantKind::Integer: output << "i "; break;
            case BbcConstantKind::Decimal: output << "d "; break;
            case BbcConstantKind::String: output << "s "; break;
            case BbcConstantKind::Boolean: output << "b "; break;
        }
        output << bytecode_.constants[i].text << "\n";
    }
    for (const auto& function : bytecode_.functions) {
        output << "deed " << function.name
               << " registers " << function.register_count
               << " locals " << function.local_count
               << " -> " << function.result_type.display() << "\n";
        for (std::size_t i = 0; i < function.instructions.size(); ++i) {
            const BbcInstruction& instruction = function.instructions[i];
            output << "  " << i << ": "
                   << bbc_opcode_name(instruction.opcode);
            switch (instruction.opcode) {
                case BbcOpcode::ConstInteger:
                case BbcOpcode::ConstDecimal:
                case BbcOpcode::ConstString:
                case BbcOpcode::ConstBoolean:
                    output << " r" << instruction.a
                           << " c" << instruction.b;
                    break;
                case BbcOpcode::Move:
                    output << " r" << instruction.a
                           << " <- r" << instruction.b;
                    break;
                case BbcOpcode::Add:
                case BbcOpcode::Subtract:
                case BbcOpcode::Multiply:
                case BbcOpcode::Divide:
                case BbcOpcode::Modulo:
                case BbcOpcode::Equal:
                case BbcOpcode::NotEqual:
                case BbcOpcode::Less:
                case BbcOpcode::LessEqual:
                case BbcOpcode::Greater:
                case BbcOpcode::GreaterEqual:
                case BbcOpcode::LogicalAnd:
                case BbcOpcode::LogicalOr:
                case BbcOpcode::ArrayGet:
                    output << " r" << instruction.a
                           << " r" << instruction.b
                           << " r" << instruction.c;
                    break;
                case BbcOpcode::LoadLocal:
                    output << " r" << instruction.a
                           << " local:" << instruction.b;
                    break;
                case BbcOpcode::StoreLocal:
                    output << " local:" << instruction.a
                           << " r" << instruction.b;
                    break;
                case BbcOpcode::ArrayMake:
                    output << " r" << instruction.a
                           << " count " << instruction.b;
                    break;
                case BbcOpcode::ArraySet:
                    output << " r" << instruction.a
                           << " r" << instruction.b
                           << " r" << instruction.c;
                    break;
                case BbcOpcode::CallDeed:
                    output << " r" << instruction.a
                           << " args " << instruction.b
                           << " deed " << instruction.c
                           << " arg-base " << instruction.branch;
                    break;
                case BbcOpcode::CallNative:
                    output << " r" << instruction.a
                           << " args " << instruction.b
                           << " native " << instruction.c
                           << " arg-base " << instruction.branch;
                    break;
                case BbcOpcode::Yield:
                    output << " r" << instruction.a;
                    break;
                case BbcOpcode::Return:
                case BbcOpcode::Halt:
                    break;
                case BbcOpcode::Jump:
                    output << " @" << instruction.branch;
                    break;
                case BbcOpcode::JumpIf:
                    output << " r" << instruction.a
                           << " @" << instruction.b
                           << " @" << instruction.c;
                    break;
            }
            output << "\n";
        }
    }
    return output.str();
}

const std::vector<Diagnostic>& BytecodeLowerer::diagnostics() const {
    return diagnostics_;
}

bool serialize_bbc(const BbcModule& module, const std::string& path,
                   std::string& error) {
    std::ofstream output(path, std::ios::binary);
    if (!output) {
        error = "cannot create bytecode file";
        return false;
    }
    write_u32(output, BbcModule::format_magic);
    write_u16(output, BbcModule::format_version);
    write_u16(output, 0);
    write_string(output, module.module_name);
    write_u32(output, static_cast<std::uint32_t>(module.constants.size()));
    for (const auto& constant : module.constants) {
        write_u32(output, static_cast<std::uint32_t>(constant.kind));
        write_string(output, constant.text);
    }
    write_u32(output, static_cast<std::uint32_t>(module.functions.size()));
    for (const auto& function : module.functions) {
        write_string(output, function.name);
        write_type(output, function.result_type);
        write_u32(output, static_cast<std::uint32_t>(function.parameter_types.size()));
        for (const auto& parameter : function.parameter_types) {
            write_type(output, parameter);
        }
        write_u32(output, function.register_count);
        write_u32(output, function.local_count);
        write_u32(output, static_cast<std::uint32_t>(function.instructions.size()));
        for (const auto& instruction : function.instructions) {
            output.put(static_cast<char>(instruction.opcode));
            output.put('\0');
            output.put('\0');
            output.put('\0');
            write_u32(output, instruction.a);
            write_u32(output, instruction.b);
            write_u32(output, instruction.c);
            write_i32(output, instruction.branch);
        }
    }
    write_u32(output, static_cast<std::uint32_t>(module.source_map.size()));
    for (const auto& map : module.source_map) {
        write_u32(output, static_cast<std::uint32_t>(map.instruction_index));
        write_u32(output, static_cast<std::uint32_t>(map.span.offset));
        write_u32(output, static_cast<std::uint32_t>(map.span.line));
        write_u32(output, static_cast<std::uint32_t>(map.span.column));
        write_u32(output, static_cast<std::uint32_t>(map.span.length));
    }
    return static_cast<bool>(output);
}

bool deserialize_bbc(const std::string& path, BbcModule& module,
                     std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "cannot open bytecode file";
        return false;
    }
    std::uint32_t magic = 0;
    std::uint16_t version = 0;
    std::uint16_t reserved = 0;
    if (!read_u32(input, magic) || magic != BbcModule::format_magic) {
        error = "invalid BBC magic";
        return false;
    }
    if (!read_u16(input, version) || version != BbcModule::format_version) {
        error = "unsupported BBC format version";
        return false;
    }
    if (!read_u16(input, reserved)) {
        error = "truncated BBC header";
        return false;
    }
    if (!read_string(input, module.module_name)) {
        error = "truncated BBC module name";
        return false;
    }
    std::uint32_t constant_count = 0;
    if (!read_u32(input, constant_count) || constant_count > 1000000) {
        error = "invalid BBC constant count";
        return false;
    }
    module.constants.clear();
    for (std::uint32_t i = 0; i < constant_count; ++i) {
        std::uint32_t kind = 0;
        BbcConstant constant;
        if (!read_u32(input, kind) ||
            kind > static_cast<std::uint32_t>(BbcConstantKind::Boolean)) {
            error = "invalid BBC constant";
            return false;
        }
        constant.kind = static_cast<BbcConstantKind>(kind);
        if (!read_string(input, constant.text)) {
            error = "truncated BBC constant";
            return false;
        }
        module.constants.push_back(std::move(constant));
    }
    std::uint32_t function_count = 0;
    if (!read_u32(input, function_count) || function_count > 1000000) {
        error = "invalid BBC function count";
        return false;
    }
    module.functions.clear();
    for (std::uint32_t i = 0; i < function_count; ++i) {
        BbcFunction function;
        if (!read_string(input, function.name)) {
            error = "truncated BBC function name";
            return false;
        }
        if (!read_type(input, function.result_type)) {
            error = "truncated BBC result type";
            return false;
        }
        std::uint32_t parameter_count = 0;
        if (!read_u32(input, parameter_count) || parameter_count > 1000000) {
            error = "invalid BBC parameter count";
            return false;
        }
        for (std::uint32_t p = 0; p < parameter_count; ++p) {
            BType parameter;
            if (!read_type(input, parameter)) {
                error = "truncated BBC parameter type";
                return false;
            }
            function.parameter_types.push_back(std::move(parameter));
        }
        std::uint32_t instruction_count = 0;
        if (!read_u32(input, function.register_count) ||
            !read_u32(input, function.local_count) ||
            !read_u32(input, instruction_count)) {
            error = "truncated BBC function metadata";
            return false;
        }
        if (instruction_count > 10000000) {
            error = "invalid BBC instruction count";
            return false;
        }
        for (std::uint32_t n = 0; n < instruction_count; ++n) {
            unsigned char opcode = 0;
            input.read(reinterpret_cast<char*>(&opcode), 1);
            input.ignore(3);
            BbcInstruction instruction;
            instruction.opcode = static_cast<BbcOpcode>(opcode);
            if (!read_u32(input, instruction.a) ||
                !read_u32(input, instruction.b) ||
                !read_u32(input, instruction.c) ||
                !read_i32(input, instruction.branch)) {
                error = "truncated BBC instruction";
                return false;
            }
            function.instructions.push_back(instruction);
        }
        module.functions.push_back(std::move(function));
    }
    std::uint32_t map_count = 0;
    if (!read_u32(input, map_count) || map_count > 10000000) {
        error = "invalid BBC source map count";
        return false;
    }
    module.source_map.clear();
    for (std::uint32_t i = 0; i < map_count; ++i) {
        BbcSourceMap map;
        std::uint32_t offset = 0;
        std::uint32_t line = 0;
        std::uint32_t column = 0;
        std::uint32_t length = 0;
        std::uint32_t instruction_index = 0;
        if (!read_u32(input, instruction_index) ||
            !read_u32(input, offset) ||
            !read_u32(input, line) ||
            !read_u32(input, column) ||
            !read_u32(input, length)) {
            error = "truncated BBC source map";
            return false;
        }
        map.instruction_index = instruction_index;
        map.span = {offset, line, column, length};
        module.source_map.push_back(map);
    }
    return true;
}

std::vector<Diagnostic> BytecodeVerifier::verify(const BbcModule& module,
                                                 const SourceText& source,
                                                 const RuntimeNativeRegistry* natives) {
    std::vector<Diagnostic> diagnostics;
    auto error = [&](const std::string& code, const std::string& message) {
        diagnostics.push_back({
            Severity::Error, "bytecode-verifier", code, message,
            source.path, 1, 1, 1
        });
    };
    if (module.module_name.empty()) {
        error("B6101", "BBC module has no name");
    }
    for (const auto& function : module.functions) {
        if (function.name.empty()) {
            error("B6102", "BBC function has no name");
        }
        if (function.instructions.empty()) {
            error("B6103", "BBC function '" + function.name +
                  "' has no instructions");
        }
        for (std::size_t i = 0; i < function.instructions.size(); ++i) {
            const BbcInstruction& instruction = function.instructions[i];
            std::uint8_t raw = static_cast<std::uint8_t>(instruction.opcode);
            if (raw < 0x10 || raw > 0x7F ||
                (raw >= 0x14 && raw < 0x20) ||
                (raw >= 0x26 && raw < 0x30) ||
                (raw >= 0x38 && raw < 0x40) ||
                (raw >= 0x42 && raw < 0x50) ||
                (raw >= 0x53 && raw < 0x60) ||
                (raw > 0x63 && raw < 0x70) ||
                (raw >= 0x72 && raw < 0x7F)) {
                error("B6104", "invalid BBC opcode");
            }
            switch (instruction.opcode) {
                case BbcOpcode::ConstInteger:
                case BbcOpcode::ConstDecimal:
                case BbcOpcode::ConstString:
                case BbcOpcode::ConstBoolean:
                    if (instruction.a >= function.register_count ||
                        instruction.b >= module.constants.size()) {
                        error("B6105", "invalid constant instruction operands");
                    }
                    break;
                case BbcOpcode::Move:
                    if (instruction.a >= function.register_count ||
                        instruction.b >= function.register_count) {
                        error("B6106", "invalid move register operands");
                    }
                    break;
                case BbcOpcode::Add:
                case BbcOpcode::Subtract:
                case BbcOpcode::Multiply:
                case BbcOpcode::Divide:
                case BbcOpcode::Modulo:
                case BbcOpcode::Equal:
                case BbcOpcode::NotEqual:
                case BbcOpcode::Less:
                case BbcOpcode::LessEqual:
                case BbcOpcode::Greater:
                case BbcOpcode::GreaterEqual:
                case BbcOpcode::LogicalAnd:
                case BbcOpcode::LogicalOr:
                case BbcOpcode::ArrayGet:
                    if (instruction.a >= function.register_count ||
                        instruction.b >= function.register_count ||
                        instruction.c >= function.register_count) {
                        error("B6106", "invalid register operands");
                    }
                    break;
                case BbcOpcode::LoadLocal:
                    if (instruction.a >= function.register_count ||
                        instruction.b >= function.local_count) {
                        error("B6107", "invalid local load operands");
                    }
                    break;
                case BbcOpcode::StoreLocal:
                    if (instruction.a >= function.local_count ||
                        instruction.b >= function.register_count) {
                        error("B6107", "invalid local store operands");
                    }
                    break;
                case BbcOpcode::ArrayMake:
                    if (instruction.a >= function.register_count) {
                        error("B6108", "invalid array make register");
                    }
                    break;
                case BbcOpcode::ArraySet:
                    if (instruction.a >= function.register_count ||
                        instruction.b >= function.register_count ||
                        instruction.c >= function.register_count) {
                        error("B6108", "invalid array set registers");
                    }
                    break;
                case BbcOpcode::CallDeed:
                    if (instruction.a >= function.register_count ||
                        instruction.c >= module.functions.size()) {
                        error("B6109", "invalid deed call operands");
                    } else if (instruction.b !=
                               module.functions[instruction.c].parameter_types.size()) {
                        error("B6110", "invalid deed call argument count");
                    }
                    break;
                case BbcOpcode::CallNative: {
                    if (instruction.a >= function.register_count ||
                        instruction.branch < 0 ||
                        static_cast<std::uint64_t>(instruction.branch) +
                                instruction.b >
                            function.register_count) {
                        error("B6114", "invalid native call operands");
                        break;
                    }
                    const RuntimeNativeFunction* registered =
                        natives ? natives->find(instruction.c) : nullptr;
                    std::pair<std::size_t, std::size_t> arity;
                    if (registered) {
                        arity = {registered->minimum_arity,
                                 registered->maximum_arity};
                    } else {
                        const char* name = runtime_native_name(
                            static_cast<RuntimeNativeId>(instruction.c));
                        if (std::string(name) == "unknown") {
                            error("B6115", "unregistered native function id");
                            break;
                        }
                        arity = runtime_native_arity(
                            static_cast<RuntimeNativeId>(instruction.c));
                    }
                    if (instruction.b < arity.first ||
                        instruction.b > arity.second) {
                        error("B6116", "invalid native call argument count");
                    }
                    break;
                }
                case BbcOpcode::Yield:
                    if (instruction.a >= function.register_count ||
                        function.result_type.kind == TypeKind::Void) {
                        error("B6111", "invalid yield instruction");
                    }
                    break;
                case BbcOpcode::Return:
                    if (function.result_type.kind != TypeKind::Void) {
                        error("B6111", "non-void deed returned without value");
                    }
                    break;
                case BbcOpcode::Jump:
                    if (instruction.branch < 0 ||
                        instruction.branch >=
                            static_cast<std::int32_t>(function.instructions.size())) {
                        error("B6112", "invalid jump target");
                    }
                    break;
                case BbcOpcode::JumpIf:
                    if (instruction.a >= function.register_count ||
                        instruction.b >= function.instructions.size() ||
                        instruction.c >= function.instructions.size()) {
                        error("B6112", "invalid conditional branch target");
                    }
                    break;
                case BbcOpcode::Halt:
                    break;
            }
            if (i + 1 == function.instructions.size()) {
                bool terminates =
                    instruction.opcode == BbcOpcode::Jump ||
                    instruction.opcode == BbcOpcode::JumpIf ||
                    instruction.opcode == BbcOpcode::Yield ||
                    instruction.opcode == BbcOpcode::Return ||
                    instruction.opcode == BbcOpcode::Halt;
                if (!terminates) {
                    error("B6113", "BBC function has no final terminator");
                }
            }
        }
    }
    return diagnostics;
}

std::string disassemble_bbc(const BbcModule& module) {
    std::ostringstream output;
    output << "BBC " << BbcModule::format_version
           << " module " << module.module_name << "\n";
    output << "constants " << module.constants.size() << "\n";
    for (std::size_t i = 0; i < module.constants.size(); ++i) {
        output << "  c" << i << " ";
        switch (module.constants[i].kind) {
            case BbcConstantKind::Integer: output << "i "; break;
            case BbcConstantKind::Decimal: output << "d "; break;
            case BbcConstantKind::String: output << "s "; break;
            case BbcConstantKind::Boolean: output << "b "; break;
        }
        output << module.constants[i].text << "\n";
    }
    for (const auto& function : module.functions) {
        output << "deed " << function.name
               << " registers " << function.register_count
               << " locals " << function.local_count
               << " -> " << function.result_type.display() << "\n";
        for (std::size_t i = 0; i < function.instructions.size(); ++i) {
            const BbcInstruction& instruction = function.instructions[i];
            output << "  " << i << ": "
                   << bbc_opcode_name(instruction.opcode);
            switch (instruction.opcode) {
                case BbcOpcode::ConstInteger:
                case BbcOpcode::ConstDecimal:
                case BbcOpcode::ConstString:
                case BbcOpcode::ConstBoolean:
                    output << " r" << instruction.a << " c" << instruction.b;
                    break;
                case BbcOpcode::Move:
                    output << " r" << instruction.a
                           << " <- r" << instruction.b;
                    break;
                case BbcOpcode::Add: case BbcOpcode::Subtract:
                case BbcOpcode::Multiply: case BbcOpcode::Divide:
                case BbcOpcode::Modulo: case BbcOpcode::Equal:
                case BbcOpcode::NotEqual: case BbcOpcode::Less:
                case BbcOpcode::LessEqual: case BbcOpcode::Greater:
                case BbcOpcode::GreaterEqual: case BbcOpcode::LogicalAnd:
                case BbcOpcode::LogicalOr: case BbcOpcode::ArrayGet:
                    output << " r" << instruction.a
                           << " r" << instruction.b
                           << " r" << instruction.c;
                    break;
                case BbcOpcode::LoadLocal:
                    output << " r" << instruction.a
                           << " local:" << instruction.b;
                    break;
                case BbcOpcode::StoreLocal:
                    output << " local:" << instruction.a
                           << " r" << instruction.b;
                    break;
                case BbcOpcode::ArrayMake:
                    output << " r" << instruction.a
                           << " count " << instruction.b;
                    break;
                case BbcOpcode::ArraySet:
                    output << " r" << instruction.a
                           << " r" << instruction.b
                           << " r" << instruction.c;
                    break;
                case BbcOpcode::CallDeed:
                case BbcOpcode::CallNative:
                    output << " r" << instruction.a
                           << " args " << instruction.b
                           << (instruction.opcode == BbcOpcode::CallDeed
                                   ? " deed " : " native ")
                           << instruction.c
                           << " arg-base " << instruction.branch;
                    break;
                case BbcOpcode::Yield:
                    output << " r" << instruction.a;
                    break;
                case BbcOpcode::Return:
                case BbcOpcode::Halt:
                    break;
                case BbcOpcode::Jump:
                    output << " @" << instruction.branch;
                    break;
                case BbcOpcode::JumpIf:
                    output << " r" << instruction.a
                           << " @" << instruction.b
                           << " @" << instruction.c;
                    break;
            }
            output << "\n";
        }
    }
    return output.str();
}

} // namespace bhasa
