#pragma once

#include "bytecode.hpp"
#include "diagnostic.hpp"
#include "runtime.hpp"
#include "source_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bhasa {

using VmValue = RuntimeValue;
using VmValueKind = RuntimeValueKind;

struct VmOutput {
    std::vector<std::string> lines;
};

struct VmError {
    std::string code;
    std::string message;
    std::size_t instruction_index = 0;
    SourceSpan span;
};

struct VmFrame {
    std::size_t function_index = 0;
    std::size_t pc = 0;
    std::vector<VmValue> registers;
    std::vector<VmValue> locals;
};

class Bvm {
public:
    Bvm(SourceText source, BbcModule module);

    bool execute(std::size_t entry_function = 0);
    bool execute_named(const std::string& function_name);
    const VmOutput& output() const;
    const std::vector<VmError>& errors() const;
    std::optional<VmValue> return_value() const;
    std::size_t instruction_count() const;
    RuntimeMemorySnapshot memory_snapshot() const;
    bool register_native_function(RuntimeNativeFunction function);

    void set_instruction_limit(std::size_t limit);
    void set_call_limit(std::size_t limit);
    void set_program_arguments(std::vector<std::string> arguments);

private:
    SourceText source_;
    BbcModule module_;
    VmOutput output_;
    std::vector<VmError> errors_;
    std::vector<VmFrame> frames_;
    std::optional<VmValue> return_value_;
    RuntimeHeap heap_;
    RuntimeNativeRegistry native_functions_;
    std::size_t instruction_count_ = 0;
    std::size_t instruction_limit_ = 1000000;
    std::size_t call_limit_ = 1024;

    void runtime_error(const std::string& code,
                       const std::string& message,
                       std::size_t instruction_index);
    SourceSpan source_span(std::size_t function_index,
                           std::size_t instruction_index) const;
    bool register_required(VmFrame& frame,
                           std::uint32_t index,
                           std::size_t instruction_index);
    bool local_required(VmFrame& frame,
                        std::uint32_t index,
                        std::size_t instruction_index);
};

bool load_verified_bbc(const std::string& path,
                       BbcModule& module,
                       std::string& error);

} // namespace bhasa
