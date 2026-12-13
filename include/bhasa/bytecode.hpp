#pragma once

#include "diagnostic.hpp"
#include "ir.hpp"
#include "runtime.hpp"
#include "source_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace bhasa {

enum class BbcOpcode : std::uint8_t {
    ConstInteger = 0x10,
    ConstDecimal = 0x11,
    ConstString = 0x12,
    ConstBoolean = 0x13,
    Move = 0x20,
    Add = 0x21,
    Subtract = 0x22,
    Multiply = 0x23,
    Divide = 0x24,
    Modulo = 0x25,
    Equal = 0x30,
    NotEqual = 0x31,
    Less = 0x32,
    LessEqual = 0x33,
    Greater = 0x34,
    GreaterEqual = 0x35,
    LogicalAnd = 0x36,
    LogicalOr = 0x37,
    LoadLocal = 0x40,
    StoreLocal = 0x41,
    ArrayMake = 0x50,
    ArrayGet = 0x51,
    ArraySet = 0x52,
    CallDeed = 0x60,
    Yield = 0x61,
    Return = 0x62,
    CallNative = 0x63,
    Jump = 0x70,
    JumpIf = 0x71,
    Halt = 0x7F
};

enum class BbcConstantKind : std::uint8_t {
    Integer,
    Decimal,
    String,
    Boolean
};

struct BbcConstant {
    BbcConstantKind kind;
    std::string text;
};

struct BbcSourceMap {
    std::size_t instruction_index;
    SourceSpan span;
};

struct BbcInstruction {
    BbcOpcode opcode;
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t c = 0;
    std::int32_t branch = 0;
};

struct BbcFunction {
    std::string name;
    BType result_type;
    std::vector<BType> parameter_types;
    std::uint32_t register_count = 0;
    std::uint32_t local_count = 0;
    std::vector<BbcInstruction> instructions;
};

struct BbcModule {
    static constexpr std::uint32_t format_magic = 0x31434242;
    static constexpr std::uint16_t format_version = 1;

    std::string module_name;
    std::vector<BbcConstant> constants;
    std::vector<BbcFunction> functions;
    std::vector<BbcSourceMap> source_map;
};

class BytecodeVerifier {
public:
    static std::vector<Diagnostic> verify(const BbcModule& module,
                                          const SourceText& source,
                                          const RuntimeNativeRegistry* natives = nullptr);
};

class BytecodeLowerer {
public:
    BytecodeLowerer(SourceText source, const IrModule& ir);

    BbcModule lower();
    std::string disassemble() const;
    const std::vector<Diagnostic>& diagnostics() const;

private:
    SourceText source_;
    const IrModule& ir_;
    BbcModule bytecode_;
    std::vector<Diagnostic> diagnostics_;

    void error(const SourceSpan& span, const std::string& code,
               const std::string& message);
    std::uint32_t add_constant(const BbcConstant& constant);
};

bool serialize_bbc(const BbcModule& module, const std::string& path,
                   std::string& error);
bool deserialize_bbc(const std::string& path, BbcModule& module,
                     std::string& error);
const char* bbc_opcode_name(BbcOpcode opcode);
std::string disassemble_bbc(const BbcModule& module);

} // namespace bhasa
