#include "bhasa/optimizer.hpp"

#include <algorithm>
#include <charconv>
#include <unordered_map>
#include <unordered_set>
#include <sstream>

namespace bhasa {

namespace {

std::string operand_key(const IrValue& value) {
    if (value.kind == IrValueKind::Register) {
        return "r" + std::to_string(value.id);
    }
    if (value.kind == IrValueKind::Local) {
        return "l" + std::to_string(value.id);
    }
    return "c:" + value.text;
}

bool is_constant_integer(const std::string& text, long long& value) {
    value = 0;
    auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool side_effect_free(IrOpcode opcode) {
    return opcode == IrOpcode::MarkConst ||
           opcode == IrOpcode::CopyValue ||
           opcode == IrOpcode::Arithmetic ||
           opcode == IrOpcode::Compare ||
           opcode == IrOpcode::LocalGet ||
           opcode == IrOpcode::ArrayMake ||
           opcode == IrOpcode::ArrayGet;
}

bool block_terminator(IrOpcode opcode) {
    return opcode == IrOpcode::Jump ||
           opcode == IrOpcode::BranchTest ||
           opcode == IrOpcode::YieldResult ||
           opcode == IrOpcode::ReturnVoid ||
           opcode == IrOpcode::ThrowMark;
}

IrValue constant_value(const IrInstruction& instruction) {
    if (instruction.operands.size() == 1 &&
        instruction.operands[0].kind == IrValueKind::Constant) {
        return instruction.operands[0];
    }
    return IrValue{};
}

class ConstantFoldPass : public IrOptimizationPass {
public:
    const char* name() const override { return "constant-folding"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                std::unordered_map<std::size_t, IrValue> constants;
                std::vector<IrInstruction> rewritten;
                rewritten.reserve(block.instructions.size());
                for (const auto& instruction : block.instructions) {
                    if (instruction.opcode == IrOpcode::MarkConst) {
                        if (instruction.result.kind == IrValueKind::Register &&
                            instruction.operands.size() == 1) {
                            constants[instruction.result.id] =
                                instruction.operands[0];
                        }
                        rewritten.push_back(instruction);
                        continue;
                    }

                    IrInstruction next = instruction;
                    if ((instruction.opcode == IrOpcode::Arithmetic ||
                         instruction.opcode == IrOpcode::Compare) &&
                        instruction.operands.size() == 2) {
                        IrValue left = constants.count(instruction.operands[0].id)
                            ? constants[instruction.operands[0].id]
                            : instruction.operands[0];
                        IrValue right = constants.count(instruction.operands[1].id)
                            ? constants[instruction.operands[1].id]
                            : instruction.operands[1];
                        long long a = 0;
                        long long b = 0;
                        bool integers =
                            is_constant_integer(left.text, a) &&
                            is_constant_integer(right.text, b);
                        bool folded = false;
                        std::string result;
                        if (integers) {
                            if (instruction.operation == "+" ) {
                                result = std::to_string(a + b); folded = true;
                            } else if (instruction.operation == "-" ) {
                                result = std::to_string(a - b); folded = true;
                            } else if (instruction.operation == "*" ) {
                                result = std::to_string(a * b); folded = true;
                            } else if (instruction.operation == "/" && b != 0) {
                                result = std::to_string(a / b); folded = true;
                            } else if (instruction.operation == "%" && b != 0) {
                                result = std::to_string(a % b); folded = true;
                            } else if (instruction.operation == "==" ) {
                                result = a == b ? "true" : "false"; folded = true;
                            } else if (instruction.operation == "!=" ) {
                                result = a != b ? "true" : "false"; folded = true;
                            } else if (instruction.operation == "<" ) {
                                result = a < b ? "true" : "false"; folded = true;
                            } else if (instruction.operation == "<=" ) {
                                result = a <= b ? "true" : "false"; folded = true;
                            } else if (instruction.operation == ">" ) {
                                result = a > b ? "true" : "false"; folded = true;
                            } else if (instruction.operation == ">=" ) {
                                result = a >= b ? "true" : "false"; folded = true;
                            }
                        }
                        if (folded) {
                            BType type = instruction.result.type;
                            next.opcode = IrOpcode::MarkConst;
                            next.operation = "folded";
                            next.operands = {{
                                IrValueKind::Constant, result, 0,
                                instruction.opcode == IrOpcode::Compare
                                    ? BType::primitive("Boolean")
                                    : type
                            }};
                            constants[instruction.result.id] = next.operands[0];
                            ++stats.constant_folded;
                            changed = true;
                        }
                    }
                    rewritten.push_back(next);
                }
                block.instructions = std::move(rewritten);
            }
        }
        return changed;
    }
};

class ConstantPropagationPass : public IrOptimizationPass {
public:
    const char* name() const override { return "constant-propagation"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                std::unordered_map<std::size_t, IrValue> constants;
                for (auto& instruction : block.instructions) {
                    if (instruction.opcode == IrOpcode::MarkConst &&
                        instruction.operands.size() == 1 &&
                        instruction.operands[0].kind == IrValueKind::Constant) {
                        constants[instruction.result.id] =
                            instruction.operands[0];
                    }
                    for (auto& operand : instruction.operands) {
                        if (operand.kind == IrValueKind::Register &&
                            constants.count(operand.id)) {
                            operand = constants[operand.id];
                            ++stats.constants_propagated;
                            changed = true;
                        }
                    }
                }
            }
        }
        return changed;
    }
};

class AlgebraicSimplificationPass : public IrOptimizationPass {
public:
    const char* name() const override { return "algebraic-simplification"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                for (auto& instruction : block.instructions) {
                    if (instruction.opcode != IrOpcode::Arithmetic ||
                        instruction.operands.size() != 2) continue;
                    long long left = 0;
                    long long right = 0;
                    bool left_const =
                        is_constant_integer(instruction.operands[0].text, left);
                    bool right_const =
                        is_constant_integer(instruction.operands[1].text, right);
                    bool simplify = false;
                    std::string value;
                    if (instruction.operation == "+" && right_const && right == 0) {
                        value = instruction.operands[0].text;
                        simplify = true;
                    } else if (instruction.operation == "+" && left_const && left == 0) {
                        value = instruction.operands[1].text;
                        simplify = true;
                    } else if (instruction.operation == "*" && right_const && right == 1) {
                        value = instruction.operands[0].text;
                        simplify = true;
                    } else if (instruction.operation == "*" && left_const && left == 1) {
                        value = instruction.operands[1].text;
                        simplify = true;
                    } else if (instruction.operation == "*" &&
                               ((left_const && left == 0) ||
                                (right_const && right == 0))) {
                        value = "0";
                        simplify = true;
                    } else if (instruction.operation == "- " &&
                               operand_key(instruction.operands[0]) ==
                               operand_key(instruction.operands[1])) {
                        value = "0";
                        simplify = true;
                    }
                    if (simplify) {
                        instruction.opcode = IrOpcode::MarkConst;
                        instruction.operation = "algebraic";
                        instruction.operands = {{
                            IrValueKind::Constant, value, 0,
                            instruction.result.type
                        }};
                        ++stats.algebraic_simplifications;
                        changed = true;
                    }
                }
            }
        }
        return changed;
    }
};

class CopyPropagationPass : public IrOptimizationPass {
public:
    const char* name() const override { return "copy-propagation"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                std::unordered_map<std::size_t, IrValue> copies;
                for (auto& instruction : block.instructions) {
                    if (instruction.opcode == IrOpcode::CopyValue &&
                        instruction.operands.size() == 1) {
                        copies[instruction.result.id] =
                            instruction.operands[0];
                        ++stats.copies_propagated;
                        changed = true;
                    }
                    for (auto& operand : instruction.operands) {
                        if (operand.kind == IrValueKind::Register &&
                            copies.count(operand.id)) {
                            operand = copies[operand.id];
                            ++stats.copies_propagated;
                        }
                    }
                }
            }
        }
        return changed;
    }
};

class CommonSubexpressionPass : public IrOptimizationPass {
public:
    const char* name() const override { return "common-subexpression-elimination"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                std::unordered_map<std::string, IrValue> expressions;
                std::vector<IrInstruction> kept;
                for (const auto& instruction : block.instructions) {
                    if (instruction.opcode == IrOpcode::Arithmetic ||
                        instruction.opcode == IrOpcode::Compare) {
                        std::string key =
                            std::to_string(static_cast<int>(instruction.opcode)) +
                            ":" + instruction.operation;
                        for (const auto& operand : instruction.operands) {
                            key += ":" + operand_key(operand);
                        }
                        if (expressions.count(key)) {
                            IrInstruction copy;
                            copy.opcode = IrOpcode::CopyValue;
                            copy.operation = "reuse";
                            copy.operands = {expressions[key]};
                            copy.result = instruction.result;
                            copy.span = instruction.span;
                            kept.push_back(copy);
                            ++stats.common_subexpressions_removed;
                            changed = true;
                        } else {
                            expressions[key] = instruction.result;
                            kept.push_back(instruction);
                        }
                    } else {
                        kept.push_back(instruction);
                    }
                }
                block.instructions = std::move(kept);
            }
        }
        return changed;
    }
};

class RedundantInstructionPass : public IrOptimizationPass {
public:
    const char* name() const override { return "redundant-instruction-elimination"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                std::unordered_map<std::string, IrValue> seen;
                std::vector<IrInstruction> kept;
                for (const auto& instruction : block.instructions) {
                    if (side_effect_free(instruction.opcode)) {
                        std::string key =
                            std::to_string(static_cast<int>(instruction.opcode)) +
                            ":" + instruction.operation;
                        for (const auto& operand : instruction.operands) {
                            key += ":" + operand_key(operand);
                        }
                        if (seen.count(key)) {
                            IrInstruction copy;
                            copy.opcode = IrOpcode::CopyValue;
                            copy.operation = "redundant-reuse";
                            copy.operands = {seen[key]};
                            copy.result = instruction.result;
                            copy.span = instruction.span;
                            kept.push_back(copy);
                            ++stats.redundant_instructions_removed;
                            changed = true;
                        } else {
                            seen[key] = instruction.result;
                            kept.push_back(instruction);
                        }
                    } else {
                        kept.push_back(instruction);
                    }
                }
                block.instructions = std::move(kept);
            }
        }
        return changed;
    }
};

class DeadCodePass : public IrOptimizationPass {
public:
    const char* name() const override { return "dead-code-elimination"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            std::unordered_set<std::size_t> function_used_registers;
            for (const auto& block : function.blocks) {
                for (const auto& instruction : block.instructions) {
                    for (const auto& operand : instruction.operands) {
                        if (operand.kind == IrValueKind::Register) {
                            function_used_registers.insert(operand.id);
                        }
                    }
                }
            }
            for (auto& block : function.blocks) {
                std::unordered_set<std::size_t> live;
                for (const auto& instruction : block.instructions) {
                    if (!side_effect_free(instruction.opcode)) {
                        for (const auto& operand : instruction.operands) {
                            if (operand.kind == IrValueKind::Register) {
                                live.insert(operand.id);
                            }
                        }
                    }
                }
                std::vector<IrInstruction> kept;
                kept.reserve(block.instructions.size());
                for (auto it = block.instructions.rbegin();
                     it != block.instructions.rend(); ++it) {
                    const IrInstruction& instruction = *it;
                    bool needed = !side_effect_free(instruction.opcode);
                    if (instruction.result.kind == IrValueKind::Register &&
                        (live.count(instruction.result.id) ||
                         function_used_registers.count(instruction.result.id))) {
                        needed = true;
                    }
                    if (needed) {
                        kept.push_back(instruction);
                        if (instruction.result.kind == IrValueKind::Register) {
                            live.erase(instruction.result.id);
                        }
                        for (const auto& operand : instruction.operands) {
                            if (operand.kind == IrValueKind::Register) {
                                live.insert(operand.id);
                            }
                        }
                    } else {
                        ++stats.dead_instructions_removed;
                        changed = true;
                    }
                }
                std::reverse(kept.begin(), kept.end());
                block.instructions = std::move(kept);
            }
        }
        return changed;
    }
};

class UnreachableBlockPass : public IrOptimizationPass {
public:
    const char* name() const override { return "unreachable-block-elimination"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            if (function.blocks.empty()) continue;
            std::unordered_map<std::string, std::vector<std::string>> edges;
            std::unordered_map<std::string, bool> exists;
            for (const auto& block : function.blocks) exists[block.name] = true;
            for (const auto& block : function.blocks) {
                for (const auto& instruction : block.instructions) {
                    if (instruction.opcode == IrOpcode::Jump ||
                        instruction.opcode == IrOpcode::BranchTest) {
                        std::size_t start =
                            instruction.opcode == IrOpcode::Jump ? 0 : 1;
                        for (std::size_t i = start;
                             i < instruction.operands.size(); ++i) {
                            if (instruction.operands[i].kind ==
                                IrValueKind::Constant) {
                                edges[block.name].push_back(
                                    instruction.operands[i].text);
                            }
                        }
                    }
                }
            }
            std::unordered_map<std::string, bool> reachable;
            std::vector<std::string> work{function.blocks.front().name};
            reachable[function.blocks.front().name] = true;
            while (!work.empty()) {
                std::string name = work.back();
                work.pop_back();
                for (const auto& next : edges[name]) {
                    if (exists[next] && !reachable[next]) {
                        reachable[next] = true;
                        work.push_back(next);
                    }
                }
            }
            std::vector<IrBlock> kept;
            for (const auto& block : function.blocks) {
                if (reachable[block.name]) kept.push_back(block);
                else {
                    ++stats.unreachable_blocks_removed;
                    changed = true;
                }
            }
            function.blocks = std::move(kept);
        }
        return changed;
    }
};

class ControlFlowSimplificationPass : public IrOptimizationPass {
public:
    const char* name() const override { return "control-flow-simplification"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                for (auto& instruction : block.instructions) {
                    if (instruction.opcode == IrOpcode::BranchTest &&
                        instruction.operands.size() == 3 &&
                        instruction.operands[1].kind ==
                            IrValueKind::Constant &&
                        instruction.operands[2].kind ==
                            IrValueKind::Constant &&
                        instruction.operands[1].text ==
                            instruction.operands[2].text) {
                        instruction.opcode = IrOpcode::Jump;
                        instruction.operation = "simplified";
                        instruction.operands = {instruction.operands[1]};
                        ++stats.control_flow_simplifications;
                        changed = true;
                    }
                }
            }
        }
        return changed;
    }
};

class BranchSimplificationPass : public IrOptimizationPass {
public:
    const char* name() const override { return "branch-simplification"; }

    bool run(IrModule& module, OptimizationStats& stats) override {
        bool changed = false;
        for (auto& function : module.functions) {
            for (auto& block : function.blocks) {
                for (auto& instruction : block.instructions) {
                    if (instruction.opcode == IrOpcode::BranchTest &&
                        instruction.operands.size() == 3) {
                        const IrValue& condition = instruction.operands[0];
                        if (condition.kind == IrValueKind::Constant) {
                            bool true_value =
                                condition.text == "true" ||
                                condition.text != "0" &&
                                condition.text != "false";
                            instruction.opcode = IrOpcode::Jump;
                            instruction.operation = "constant";
                            instruction.operands = {
                                true_value
                                    ? instruction.operands[1]
                                    : instruction.operands[2]
                            };
                            ++stats.branches_simplified;
                            changed = true;
                        }
                    }
                }
            }
        }
        return changed;
    }
};

} // namespace

std::size_t OptimizationStats::total() const {
    return constant_folded + constants_propagated +
           dead_instructions_removed + unreachable_blocks_removed +
           algebraic_simplifications + copies_propagated +
           common_subexpressions_removed +
           control_flow_simplifications + branches_simplified +
           redundant_instructions_removed;
}

OptimizationPipeline::OptimizationPipeline(
    OptimizationLevel level, SourceText source)
    : level_(level), source_(std::move(source)) {}

bool OptimizationPipeline::verify(IrModule& module,
                                  std::vector<Diagnostic>& diagnostics) {
    diagnostics = IrVerifier::verify(module, source_);
    std::vector<Diagnostic> non_unreachable;
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.code != "B5023") {
            non_unreachable.push_back(diagnostic);
        }
    }
    diagnostics = std::move(non_unreachable);
    return diagnostics.empty();
}

bool OptimizationPipeline::run(IrModule& module,
                               std::vector<Diagnostic>& diagnostics,
                               OptimizationStats& stats) {
    diagnostics = IrVerifier::verify(module, source_);
    bool pre_valid = true;
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.code != "B5023") {
            pre_valid = false;
        }
    }
    if (!pre_valid) return false;

    if (level_ == OptimizationLevel::O0) {
        applied_passes_.clear();
        return true;
    }

    std::vector<std::unique_ptr<IrOptimizationPass>> passes;
    passes.push_back(std::make_unique<ConstantFoldPass>());
    passes.push_back(std::make_unique<ConstantPropagationPass>());
    passes.push_back(std::make_unique<AlgebraicSimplificationPass>());
    passes.push_back(std::make_unique<CopyPropagationPass>());
    passes.push_back(std::make_unique<CommonSubexpressionPass>());
    passes.push_back(std::make_unique<DeadCodePass>());
    passes.push_back(std::make_unique<ControlFlowSimplificationPass>());
    passes.push_back(std::make_unique<BranchSimplificationPass>());
    passes.push_back(std::make_unique<UnreachableBlockPass>());
    if (level_ == OptimizationLevel::O2) {
        passes.push_back(std::make_unique<RedundantInstructionPass>());
    }

    for (auto& pass : passes) {
        bool changed = pass->run(module, stats);
        applied_passes_.push_back(pass->name());
        if (changed && !verify(module, diagnostics)) return false;
    }
    return verify(module, diagnostics);
}

const std::vector<std::string>& OptimizationPipeline::applied_passes() const {
    return applied_passes_;
}

} // namespace bhasa
