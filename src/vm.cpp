#include "bhasa/vm.hpp"

#include <charconv>

#include <cmath>
#include <sstream>
#include <utility>

namespace bhasa {

Bvm::Bvm(SourceText source, BbcModule module)
    : source_(std::move(source)), module_(std::move(module)) {
    install_core_native_functions(native_functions_);
}

const VmOutput& Bvm::output() const {
    return output_;
}

const std::vector<VmError>& Bvm::errors() const {
    return errors_;
}

std::optional<VmValue> Bvm::return_value() const {
    return return_value_;
}

std::size_t Bvm::instruction_count() const {
    return instruction_count_;
}

RuntimeMemorySnapshot Bvm::memory_snapshot() const {
    return heap_.memory_snapshot();
}

bool Bvm::register_native_function(RuntimeNativeFunction function) {
    return native_functions_.register_function(std::move(function));
}

void Bvm::set_instruction_limit(std::size_t limit) {
    instruction_limit_ = limit;
}

void Bvm::set_call_limit(std::size_t limit) {
    call_limit_ = limit;
}

void Bvm::set_program_arguments(std::vector<std::string> arguments) {
    set_runtime_program_arguments(std::move(arguments));
}

SourceSpan Bvm::source_span(std::size_t function_index,
                            std::size_t instruction_index) const {
    if (function_index >= module_.functions.size()) {
        return {0, 1, 1, 1};
    }
    for (const auto& map : module_.source_map) {
        if (map.instruction_index == instruction_index) return map.span;
    }
    return {0, 1, 1, 1};
}

void Bvm::runtime_error(const std::string& code,
                        const std::string& message,
                        std::size_t instruction_index) {
    std::size_t frame_index =
        frames_.empty() ? 0 : frames_.size() - 1;
    std::size_t function_index =
        frames_.empty() ? 0 : frames_[frame_index].function_index;
    errors_.push_back({
        code, message, instruction_index,
        source_span(function_index, instruction_index)
    });
}

bool Bvm::register_required(VmFrame& frame,
                            std::uint32_t index,
                            std::size_t instruction_index) {
    if (index >= frame.registers.size()) {
        runtime_error("B7001",
                      "register index out of bounds",
                      instruction_index);
        return false;
    }
    return true;
}

bool Bvm::local_required(VmFrame& frame,
                         std::uint32_t index,
                         std::size_t instruction_index) {
    if (index >= frame.locals.size()) {
        runtime_error("B7002",
                      "local index out of bounds",
                      instruction_index);
        return false;
    }
    return true;
}

bool load_verified_bbc(const std::string& path,
                       BbcModule& module,
                       std::string& error) {
    if (!deserialize_bbc(path, module, error)) return false;
    SourceText source = read_source_text(path, "");
    auto diagnostics = BytecodeVerifier::verify(module, source);
    if (!diagnostics.empty()) {
        error = diagnostics[0].message;
        return false;
    }
    return true;
}

bool Bvm::execute_named(const std::string& function_name) {
    for (std::size_t i = 0; i < module_.functions.size(); ++i) {
        if (module_.functions[i].name == function_name) {
            return execute(i);
        }
    }
    runtime_error("B7003",
                  "function '" + function_name + "' was not found",
                  0);
    return false;
}

bool Bvm::execute(std::size_t entry_function) {
    errors_.clear();
    output_.lines.clear();
    frames_.clear();
    return_value_.reset();
    instruction_count_ = 0;

    auto verification = BytecodeVerifier::verify(
        module_, source_, &native_functions_);
    if (!verification.empty()) {
        for (const auto& diagnostic : verification) {
            errors_.push_back({
                diagnostic.code, "unverified bytecode: " + diagnostic.message,
                0, {0, diagnostic.line, diagnostic.column,
                    diagnostic.length}
            });
        }
        return false;
    }
    if (entry_function >= module_.functions.size()) {
        runtime_error("B7003",
                      "entry function index out of bounds",
                      0);
        return false;
    }

    const BbcFunction& entry =
        module_.functions[entry_function];
    VmFrame entry_frame;
    entry_frame.function_index = entry_function;
    entry_frame.pc = 0;
    entry_frame.registers.assign(entry.register_count, VmValue::void_value());
    entry_frame.locals.assign(entry.local_count, VmValue::void_value());
    frames_.push_back(std::move(entry_frame));

    while (!frames_.empty()) {
        if (instruction_count_ >= instruction_limit_) {
            runtime_error("B7004",
                          "instruction execution limit exceeded",
                          frames_.back().pc);
            return false;
        }
        VmFrame& frame = frames_.back();
        const BbcFunction& function =
            module_.functions[frame.function_index];
        if (frame.pc >= function.instructions.size()) {
            runtime_error("B7005",
                          "program counter left function instruction bounds",
                          frame.pc);
            return false;
        }

        const BbcInstruction& instruction =
            function.instructions[frame.pc];
        std::size_t instruction_index = frame.pc;
        ++instruction_count_;
        ++frame.pc;

        switch (instruction.opcode) {
            case BbcOpcode::ConstInteger: {
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                if (instruction.b >= module_.constants.size()) {
                    runtime_error("B7006",
                                  "constant pool index out of bounds",
                                  instruction_index);
                    return false;
                }
                const BbcConstant& constant =
                    module_.constants[instruction.b];
                std::int64_t value = 0;
                auto result = std::from_chars(
                    constant.text.data(),
                    constant.text.data() + constant.text.size(),
                    value);
                if (constant.kind != BbcConstantKind::Integer ||
                    result.ec != std::errc{} ||
                    result.ptr != constant.text.data() + constant.text.size()) {
                    runtime_error("B7007",
                                  "invalid integer constant",
                                  instruction_index);
                    return false;
                }
                frame.registers[instruction.a] =
                    VmValue::integer_value(value);
                break;
            }
            case BbcOpcode::ConstDecimal: {
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                if (instruction.b >= module_.constants.size()) {
                    runtime_error("B7006",
                                  "constant pool index out of bounds",
                                  instruction_index);
                    return false;
                }
                const BbcConstant& constant =
                    module_.constants[instruction.b];
                try {
                    frame.registers[instruction.a] =
                        VmValue::decimal_value(std::stod(constant.text));
                } catch (...) {
                    runtime_error("B7007",
                                  "invalid decimal constant",
                                  instruction_index);
                    return false;
                }
                break;
            }
            case BbcOpcode::ConstString:
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                if (instruction.b >= module_.constants.size()) {
                    runtime_error("B7006",
                                  "constant pool index out of bounds",
                                  instruction_index);
                    return false;
                }
                frame.registers[instruction.a] =
                    VmValue::string_value(module_.constants[instruction.b].text);
                break;
            case BbcOpcode::ConstBoolean:
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                if (instruction.b >= module_.constants.size()) {
                    runtime_error("B7006",
                                  "constant pool index out of bounds",
                                  instruction_index);
                    return false;
                }
                frame.registers[instruction.a] =
                    VmValue::boolean_value(
                        module_.constants[instruction.b].text == "true");
                break;
            case BbcOpcode::Move:
                if (!register_required(frame, instruction.a,
                                       instruction_index) ||
                    !register_required(frame, instruction.b,
                                       instruction_index)) return false;
                frame.registers[instruction.a] =
                    frame.registers[instruction.b];
                break;
            case BbcOpcode::Add:
            case BbcOpcode::Subtract:
            case BbcOpcode::Multiply:
            case BbcOpcode::Divide:
            case BbcOpcode::Modulo: {
                if (!register_required(frame, instruction.a,
                                       instruction_index) ||
                    !register_required(frame, instruction.b,
                                       instruction_index) ||
                    !register_required(frame, instruction.c,
                                       instruction_index)) return false;
                VmValue& left = frame.registers[instruction.b];
                VmValue& right = frame.registers[instruction.c];
                if (left.kind() == VmValueKind::String &&
                    right.kind() == VmValueKind::String &&
                    instruction.opcode == BbcOpcode::Add) {
                    frame.registers[instruction.a] =
                        VmValue::string_value(
                            left.as_string().concat(right.as_string()).bytes());
                } else if (left.kind() == VmValueKind::Integer &&
                           right.kind() == VmValueKind::Integer) {
                    std::int64_t a = left.as_integer();
                    std::int64_t b = right.as_integer();
                    if (instruction.opcode == BbcOpcode::Divide && b == 0) {
                        runtime_error("B7008",
                                      "integer division by zero",
                                      instruction_index);
                        return false;
                    }
                    if (instruction.opcode == BbcOpcode::Modulo && b == 0) {
                        runtime_error("B7009",
                                      "integer modulo by zero",
                                      instruction_index);
                        return false;
                    }
                    std::int64_t value = 0;
                    switch (instruction.opcode) {
                        case BbcOpcode::Add: value = a + b; break;
                        case BbcOpcode::Subtract: value = a - b; break;
                        case BbcOpcode::Multiply: value = a * b; break;
                        case BbcOpcode::Divide: value = a / b; break;
                        case BbcOpcode::Modulo: value = a % b; break;
                        default: break;
                    }
                    frame.registers[instruction.a] =
                        VmValue::integer_value(value);
                } else if (left.kind() == VmValueKind::Decimal &&
                           right.kind() == VmValueKind::Decimal) {
                    double a = left.as_decimal();
                    double b = right.as_decimal();
                    if (instruction.opcode == BbcOpcode::Divide && b == 0.0) {
                        runtime_error("B7010",
                                      "decimal division by zero",
                                      instruction_index);
                        return false;
                    }
                    double value = 0.0;
                    switch (instruction.opcode) {
                        case BbcOpcode::Add: value = a + b; break;
                        case BbcOpcode::Subtract: value = a - b; break;
                        case BbcOpcode::Multiply: value = a * b; break;
                        case BbcOpcode::Divide: value = a / b; break;
                        default:
                            runtime_error("B7011",
                                          "invalid decimal arithmetic",
                                          instruction_index);
                            return false;
                    }
                    frame.registers[instruction.a] =
                        VmValue::decimal_value(value);
                } else {
                    runtime_error("B7012",
                                  "invalid arithmetic operand types",
                                  instruction_index);
                    return false;
                }
                break;
            }
            case BbcOpcode::Equal:
            case BbcOpcode::NotEqual:
            case BbcOpcode::Less:
            case BbcOpcode::LessEqual:
            case BbcOpcode::Greater:
            case BbcOpcode::GreaterEqual:
            case BbcOpcode::LogicalAnd:
            case BbcOpcode::LogicalOr: {
                if (!register_required(frame, instruction.a,
                                       instruction_index) ||
                    !register_required(frame, instruction.b,
                                       instruction_index) ||
                    !register_required(frame, instruction.c,
                                       instruction_index)) return false;
                VmValue& left = frame.registers[instruction.b];
                VmValue& right = frame.registers[instruction.c];
                bool result = false;
                if (instruction.opcode == BbcOpcode::Equal ||
                    instruction.opcode == BbcOpcode::NotEqual) {
                    result = left.equals(right);
                    if (instruction.opcode == BbcOpcode::NotEqual) {
                        result = !result;
                    }
                } else if (instruction.opcode == BbcOpcode::LogicalAnd ||
                    instruction.opcode == BbcOpcode::LogicalOr) {
                    if (left.kind() != VmValueKind::Boolean ||
                        right.kind() != VmValueKind::Boolean) {
                        runtime_error("B7013",
                                      "logical operands must be Boolean",
                                      instruction_index);
                        return false;
                    }
                    result = instruction.opcode == BbcOpcode::LogicalAnd
                        ? left.as_boolean() && right.as_boolean()
                        : left.as_boolean() || right.as_boolean();
                } else if (left.kind() == VmValueKind::Integer &&
                           right.kind() == VmValueKind::Integer) {
                    switch (instruction.opcode) {
                        case BbcOpcode::Less: result = left.as_integer() < right.as_integer(); break;
                        case BbcOpcode::LessEqual: result = left.as_integer() <= right.as_integer(); break;
                        case BbcOpcode::Greater: result = left.as_integer() > right.as_integer(); break;
                        case BbcOpcode::GreaterEqual: result = left.as_integer() >= right.as_integer(); break;
                        default: break;
                    }
                } else if (left.kind() == VmValueKind::Decimal &&
                           right.kind() == VmValueKind::Decimal) {
                    switch (instruction.opcode) {
                        case BbcOpcode::Less:
                            result = left.as_decimal() < right.as_decimal();
                            break;
                        case BbcOpcode::LessEqual:
                            result = left.as_decimal() <= right.as_decimal();
                            break;
                        case BbcOpcode::Greater:
                            result = left.as_decimal() > right.as_decimal();
                            break;
                        case BbcOpcode::GreaterEqual:
                            result = left.as_decimal() >= right.as_decimal();
                            break;
                        default:
                            runtime_error("B7014",
                                          "invalid Decimal comparison",
                                          instruction_index);
                            return false;
                    }
                } else {
                    runtime_error("B7014",
                                  "invalid comparison operand types",
                                  instruction_index);
                    return false;
                }
                frame.registers[instruction.a] =
                    VmValue::boolean_value(result);
                break;
            }
            case BbcOpcode::LoadLocal:
                if (!register_required(frame, instruction.a,
                                       instruction_index) ||
                    !local_required(frame, instruction.b,
                                    instruction_index)) return false;
                frame.registers[instruction.a] =
                    frame.locals[instruction.b];
                break;
            case BbcOpcode::StoreLocal:
                if (!local_required(frame, instruction.a,
                                    instruction_index) ||
                    !register_required(frame, instruction.b,
                                       instruction_index)) return false;
                frame.locals[instruction.a] =
                    frame.registers[instruction.b];
                break;
            case BbcOpcode::ArrayMake: {
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                std::vector<VmValue> elements;
                for (std::uint32_t i = 0; i < instruction.b; ++i) {
                    elements.push_back(VmValue::void_value());
                }
                frame.registers[instruction.a] =
                    heap_.make_array(std::move(elements));
                break;
            }
            case BbcOpcode::ArrayGet: {
                if (!register_required(frame, instruction.a,
                                       instruction_index) ||
                    !register_required(frame, instruction.b,
                                       instruction_index) ||
                    !register_required(frame, instruction.c,
                                       instruction_index)) return false;
                VmValue& array = frame.registers[instruction.b];
                VmValue& index = frame.registers[instruction.c];
                if (array.kind() != VmValueKind::Array ||
                    index.kind() != VmValueKind::Integer) {
                    runtime_error("B7015",
                                  "invalid array fetch operands",
                                  instruction_index);
                    return false;
                }
                if (index.as_integer() < 0 ||
                    static_cast<std::uint64_t>(index.as_integer()) >=
                        array.array_size()) {
                    runtime_error("B7016",
                                  "array index out of bounds",
                                  instruction_index);
                    return false;
                }
                frame.registers[instruction.a] =
                    array.array_at(
                        static_cast<std::size_t>(index.as_integer()));
                break;
            }
            case BbcOpcode::ArraySet: {
                if (!register_required(frame, instruction.a,
                                       instruction_index) ||
                    !register_required(frame, instruction.b,
                                       instruction_index) ||
                    !register_required(frame, instruction.c,
                                       instruction_index)) return false;
                const RuntimeValue& index = frame.registers[instruction.b];
                if (index.kind() != VmValueKind::Integer ||
                    index.as_integer() < 0) {
                    runtime_error("B7015",
                                  "array update index must be a non-negative Integer",
                                  instruction_index);
                    return false;
                }
                try {
                    heap_.set_array(
                        frame.registers[instruction.a],
                        static_cast<std::size_t>(index.as_integer()),
                        frame.registers[instruction.c]);
                } catch (const RuntimeError& error) {
                    runtime_error(error.code(), error.what(), instruction_index);
                    return false;
                }
                break;
            }
            case BbcOpcode::CallDeed: {
                if (instruction.c >= module_.functions.size()) {
                    runtime_error("B7018",
                                  "call target function index out of bounds",
                                  instruction_index);
                    return false;
                }
                if (frames_.size() >= call_limit_) {
                    runtime_error("B7019",
                                  "call stack limit exceeded",
                                  instruction_index);
                    return false;
                }
                const BbcFunction& target =
                    module_.functions[instruction.c];
                if (instruction.b != target.parameter_types.size()) {
                    runtime_error("B7020",
                                  "call argument count mismatch",
                                  instruction_index);
                    return false;
                }
                VmFrame callee;
                callee.function_index = instruction.c;
                callee.pc = 0;
                callee.registers.assign(
                    target.register_count, VmValue::void_value());
                callee.locals.assign(
                    target.local_count, VmValue::void_value());
                std::int32_t argument_base =
                    instruction.branch;
                for (std::uint32_t i = 0; i < instruction.b; ++i) {
                    std::uint32_t argument_register =
                        static_cast<std::uint32_t>(argument_base) + i;
                    if (!register_required(frame, argument_register,
                                           instruction_index)) return false;
                    callee.locals[i] =
                        frame.registers[argument_register];
                }
                frames_.push_back(std::move(callee));
                break;
            }
            case BbcOpcode::CallNative: {
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                std::vector<RuntimeValue> arguments;
                arguments.reserve(instruction.b);
                for (std::uint32_t i = 0; i < instruction.b; ++i) {
                    const std::uint64_t index =
                        static_cast<std::uint64_t>(instruction.branch) + i;
                    if (index >= frame.registers.size()) {
                        runtime_error("B7001",
                                      "native argument register out of bounds",
                                      instruction_index);
                        return false;
                    }
                    arguments.push_back(frame.registers[
                        static_cast<std::size_t>(index)]);
                }
                try {
                    frame.registers[instruction.a] = native_functions_.invoke(
                        instruction.c, heap_, output_.lines, arguments);
                } catch (const RuntimeError& error) {
                    runtime_error(error.code(), error.what(), instruction_index);
                    return false;
                } catch (const std::exception& error) {
                    runtime_error("R3999", error.what(), instruction_index);
                    return false;
                }
                break;
            }
            case BbcOpcode::Yield: {
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                VmValue yielded = frame.registers[instruction.a];
                return_value_ = yielded;
                frames_.pop_back();
                if (!frames_.empty()) {
                    VmFrame& caller = frames_.back();
                    std::uint32_t result_register = 0;
                    std::size_t caller_pc = caller.pc;
                    if (caller_pc > 0 &&
                        caller_pc - 1 < module_.functions[caller.function_index].instructions.size()) {
                        const BbcInstruction& caller_instruction =
                            module_.functions[caller.function_index].instructions[caller_pc - 1];
                        if (caller_instruction.opcode == BbcOpcode::CallDeed) {
                            result_register = caller_instruction.a;
                        }
                    }
                    if (register_required(caller, result_register,
                                          caller_pc)) {
                        caller.registers[result_register] =
                            yielded;
                    }
                }
                break;
            }
            case BbcOpcode::Return: {
                return_value_ = VmValue::void_value();
                frames_.pop_back();
                if (!frames_.empty()) {
                    VmFrame& caller = frames_.back();
                    std::size_t caller_pc = caller.pc;
                    if (caller_pc > 0 &&
                        caller_pc - 1 < module_.functions[caller.function_index].instructions.size()) {
                        const BbcInstruction& caller_instruction =
                            module_.functions[caller.function_index].instructions[caller_pc - 1];
                        if (caller_instruction.opcode == BbcOpcode::CallDeed &&
                            register_required(caller, caller_instruction.a,
                                              caller_pc)) {
                            caller.registers[caller_instruction.a] =
                                VmValue::void_value();
                        }
                    }
                }
                break;
            }
            case BbcOpcode::Jump: {
                if (instruction.branch < 0 ||
                    static_cast<std::size_t>(instruction.branch) >=
                        function.instructions.size()) {
                    runtime_error("B7021",
                                  "jump target out of bounds",
                                  instruction_index);
                    return false;
                }
                std::size_t target =
                    static_cast<std::size_t>(instruction.branch);
                if (target == instruction_index) {
                    frame.pc = instruction_index + 1;
                } else {
                    frame.pc = target;
                }
                break;
            }
            case BbcOpcode::JumpIf: {
                if (!register_required(frame, instruction.a,
                                       instruction_index)) return false;
                if (instruction.b >= function.instructions.size() ||
                    instruction.c >= function.instructions.size()) {
                    runtime_error("B7022",
                                  "conditional branch target out of bounds",
                                  instruction_index);
                    return false;
                }
                VmValue& condition = frame.registers[instruction.a];
                if (condition.kind() == VmValueKind::Integer) {
                    if (condition.as_integer() > 0) {
                        condition = VmValue::integer_value(condition.as_integer() - 1);
                        frame.pc = instruction.b;
                    } else {
                        frame.pc = instruction.c;
                    }
                } else if (condition.kind() == VmValueKind::Boolean) {
                    frame.pc = condition.as_boolean()
                        ? instruction.b
                        : instruction.c;
                } else {
                    runtime_error("B7023",
                                  "branch condition must be Boolean or repeat Integer",
                                  instruction_index);
                    return false;
                }
                break;
            }
            case BbcOpcode::Halt:
                return_value_ = VmValue::void_value();
                frames_.clear();
                break;
        }
    }
    return errors_.empty();
}

} // namespace bhasa
