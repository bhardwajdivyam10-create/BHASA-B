#pragma once

#include "ast.hpp"
#include "diagnostic.hpp"
#include "source_reader.hpp"
#include "types.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace bhasa {

enum class IrValueKind {
    Constant,
    Register,
    Local
};

struct IrValue {
    IrValueKind kind;
    std::string text;
    std::size_t id = 0;
    BType type{TypeKind::Unknown, "Unknown", {}};
};

enum class IrOpcode {
    MarkConst,
    CopyValue,
    Arithmetic,
    Compare,
    LocalPut,
    LocalGet,
    ArrayMake,
    ArrayGet,
    ArraySet,
    DeedCall,
    BranchTest,
    Jump,
    YieldResult,
    ReturnVoid,
    Label,
    ThrowMark
};

struct IrInstruction {
    IrOpcode opcode;
    std::string operation;
    std::vector<IrValue> operands;
    IrValue result;
    SourceSpan span;
};

struct IrBlock {
    std::string name;
    SourceSpan span;
    std::vector<IrInstruction> instructions;
};

struct IrFunction {
    std::string name;
    std::vector<std::pair<std::string, BType>> parameters;
    BType result_type;
    std::vector<IrBlock> blocks;
    SourceSpan span;
};

struct IrModule {
    std::string module_name;
    std::vector<IrFunction> functions;
};

struct IrControlFlowGraph {
    std::unordered_map<std::string, std::vector<std::string>> successors;
    std::unordered_map<std::string, std::vector<std::string>> predecessors;
    std::unordered_map<std::string, bool> reachable;
};

class IrVerifier {
public:
    static std::vector<Diagnostic> verify(const IrModule& module,
                                          const SourceText& source);
};

class IrLowerer {
public:
    IrLowerer(SourceText source, const ModuleDocument& module);

    IrModule lower();
    std::string print() const;
    const std::vector<Diagnostic>& diagnostics() const;

private:
    SourceText source_;
    const ModuleDocument& module_;
    IrModule ir_;
    std::vector<Diagnostic> diagnostics_;
    std::size_t register_id_ = 0;
    std::size_t block_id_ = 0;
    std::unordered_map<std::string, BType> locals_;
    std::unordered_map<std::string, std::size_t> local_ids_;
    std::size_t local_id_ = 0;
    BType current_result_{TypeKind::Void, "Void", {}};

    IrValue new_register(BType type);
    IrValue local_value(const std::string& name);
    IrBlock& current_block(IrFunction& function);
    std::string new_block_name(const std::string& role);
    void error(const SourceSpan& span, const std::string& code,
               const std::string& message);

    BType resolve_type(const TypeNode& type);
    BType expression_type(Expression& expression);
    IrValue lower_expression(Expression& expression, IrFunction& function,
                             IrBlock& block);
    IrBlock* lower_band(Band& band, IrFunction& function,
                        IrBlock& block);
    IrBlock* lower_statement(Statement& statement, IrFunction& function,
                             IrBlock& block);
};

} // namespace bhasa
