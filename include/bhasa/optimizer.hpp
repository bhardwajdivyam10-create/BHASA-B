#pragma once

#include "ir.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace bhasa {

enum class OptimizationLevel {
    O0,
    O1,
    O2
};

struct OptimizationStats {
    std::size_t constant_folded = 0;
    std::size_t constants_propagated = 0;
    std::size_t dead_instructions_removed = 0;
    std::size_t unreachable_blocks_removed = 0;
    std::size_t algebraic_simplifications = 0;
    std::size_t copies_propagated = 0;
    std::size_t common_subexpressions_removed = 0;
    std::size_t control_flow_simplifications = 0;
    std::size_t branches_simplified = 0;
    std::size_t redundant_instructions_removed = 0;

    std::size_t total() const;
};

class IrOptimizationPass {
public:
    virtual ~IrOptimizationPass() = default;
    virtual const char* name() const = 0;
    virtual bool run(IrModule& module, OptimizationStats& stats) = 0;
};

class OptimizationPipeline {
public:
    OptimizationPipeline(OptimizationLevel level,
                         SourceText source);

    bool run(IrModule& module,
             std::vector<Diagnostic>& diagnostics,
             OptimizationStats& stats);
    const std::vector<std::string>& applied_passes() const;

private:
    OptimizationLevel level_;
    SourceText source_;
    std::vector<std::string> applied_passes_;

    bool verify(IrModule& module,
                std::vector<Diagnostic>& diagnostics);
};

} // namespace bhasa
