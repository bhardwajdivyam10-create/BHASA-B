#include "bhasa/ir.hpp"
#include "bhasa/optimizer.hpp"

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

bhasa::IrValue reg(std::size_t id, bhasa::BType type) {
    return {bhasa::IrValueKind::Register, "thread.value", id, type};
}

bhasa::IrValue constant(const std::string& text, bhasa::BType type) {
    return {bhasa::IrValueKind::Constant, text, 0, type};
}

bhasa::IrModule arithmetic_module() {
    bhasa::IrModule module;
    module.module_name = "opt";
    bhasa::IrFunction function;
    function.name = "number";
    function.result_type = bhasa::BType::primitive("Integer");
    bhasa::IrBlock block;
    block.name = "entry";
    block.span = {0, 1, 1, 1};
    bhasa::IrValue left = reg(1, bhasa::BType::primitive("Integer"));
    bhasa::IrValue right = reg(2, bhasa::BType::primitive("Integer"));
    bhasa::IrValue result = reg(3, bhasa::BType::primitive("Integer"));
    block.instructions.push_back({
        bhasa::IrOpcode::MarkConst, "literal",
        {constant("2", bhasa::BType::primitive("Integer"))},
        left, block.span
    });
    block.instructions.push_back({
        bhasa::IrOpcode::MarkConst, "literal",
        {constant("3", bhasa::BType::primitive("Integer"))},
        right, block.span
    });
    block.instructions.push_back({
        bhasa::IrOpcode::Arithmetic, "+", {left, right},
        result, block.span
    });
    block.instructions.push_back({
        bhasa::IrOpcode::YieldResult, "yield", {result},
        reg(4, bhasa::BType::primitive("Integer")), block.span
    });
    function.blocks.push_back(block);
    module.functions.push_back(function);
    return module;
}

bhasa::IrModule side_effect_module() {
    bhasa::IrModule module;
    module.module_name = "effects";
    bhasa::IrFunction function;
    function.name = "main";
    function.result_type = bhasa::BType::primitive("Void");
    bhasa::IrBlock block;
    block.name = "entry";
    block.span = {0, 1, 1, 1};
    bhasa::IrValue local = {
        bhasa::IrValueKind::Local, "value", 1,
        bhasa::BType::primitive("Integer")
    };
    bhasa::IrValue value = reg(1, bhasa::BType::primitive("Integer"));
    block.instructions.push_back({
        bhasa::IrOpcode::MarkConst, "literal",
        {constant("7", bhasa::BType::primitive("Integer"))},
        value, block.span
    });
    block.instructions.push_back({
        bhasa::IrOpcode::LocalPut, "bind", {value},
        local, block.span
    });
    block.instructions.push_back({
        bhasa::IrOpcode::DeedCall, "main", {},
        reg(2, bhasa::BType::primitive("Void")), block.span
    });
    block.instructions.push_back({
        bhasa::IrOpcode::ReturnVoid, "finish", {},
        reg(3, bhasa::BType::primitive("Void")), block.span
    });
    function.blocks.push_back(block);
    module.functions.push_back(function);
    bhasa::IrFunction side_effect;
    side_effect.name = "side-effect";
    side_effect.result_type = bhasa::BType::primitive("Void");
    bhasa::IrBlock side_block;
    side_block.name = "entry";
    side_block.span = {0, 2, 1, 1};
    side_block.instructions.push_back({
        bhasa::IrOpcode::ReturnVoid, "finish", {},
        reg(4, bhasa::BType::primitive("Void")), side_block.span
    });
    side_effect.blocks.push_back(side_block);
    module.functions.push_back(side_effect);
    return module;
}

} // namespace

int main() {
    bhasa::SourceText source =
        bhasa::read_source_text("optimizer.bhasa", "");

    {
        bhasa::IrModule module = arithmetic_module();
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(ok, "constant-folding pipeline verification");
        expect(stats.constant_folded >= 1,
               "constant folding demonstration");
        expect(stats.constant_folded >= 1 ||
               stats.algebraic_simplifications >= 1,
               "constant arithmetic is optimized");
    }

    {
        bhasa::IrModule module;
        module.module_name = "algebra";
        bhasa::IrFunction function;
        function.name = "main";
        function.result_type = bhasa::BType::primitive("Integer");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        bhasa::IrValue left = reg(1, bhasa::BType::primitive("Integer"));
        bhasa::IrValue right = reg(2, bhasa::BType::primitive("Integer"));
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal",
            {constant("0", bhasa::BType::primitive("Integer"))},
            left, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal",
            {constant("9", bhasa::BType::primitive("Integer"))},
            right, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::Arithmetic, "*", {left, right},
            reg(3, bhasa::BType::primitive("Integer")), block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::YieldResult, "yield",
            {reg(3, bhasa::BType::primitive("Integer"))},
            reg(4, bhasa::BType::primitive("Integer")), block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(ok, "algebraic pipeline verification");
        expect(stats.algebraic_simplifications >= 1 ||
               stats.constant_folded >= 1,
               "algebraic simplification or folding demonstrated");
    }

    {
        bhasa::IrModule module;
        module.module_name = "branch";
        bhasa::IrFunction function;
        function.name = "main";
        function.result_type = bhasa::BType::primitive("Void");
        bhasa::IrBlock entry;
        entry.name = "entry";
        entry.span = {0, 1, 1, 1};
        entry.instructions.push_back({
            bhasa::IrOpcode::BranchTest, "constant",
            {constant("true", bhasa::BType::primitive("Boolean")),
             constant("yes", bhasa::BType::primitive("String")),
             constant("no", bhasa::BType::primitive("String"))},
            reg(1, bhasa::BType::primitive("Void")), entry.span
        });
        bhasa::IrBlock yes;
        yes.name = "yes";
        yes.span = {0, 2, 1, 1};
        yes.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            reg(2, bhasa::BType::primitive("Void")), yes.span
        });
        bhasa::IrBlock no;
        no.name = "no";
        no.span = {0, 3, 1, 1};
        no.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            reg(3, bhasa::BType::primitive("Void")), no.span
        });
        function.blocks.push_back(entry);
        function.blocks.push_back(yes);
        function.blocks.push_back(no);
        module.functions.push_back(function);
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        if (!ok) {
            for (const auto& diagnostic : diagnostics) {
                std::cerr << "DIAG " << diagnostic.code << " "
                          << diagnostic.message << "\n";
            }
        }
        expect(ok, "branch simplification pipeline verification");
        expect(stats.branches_simplified >= 1,
               "constant branch simplification demonstration");
        bool jump = false;
        for (const auto& instruction : module.functions[0].blocks[0].instructions) {
            jump |= instruction.opcode == bhasa::IrOpcode::Jump;
        }
        expect(jump, "constant branch becomes unconditional jump");
        expect(stats.unreachable_blocks_removed >= 1,
               "unreachable block elimination demonstration");
    }

    {
        bhasa::IrModule module = side_effect_module();
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        if (!ok) {
            for (const auto& diagnostic : diagnostics) {
                std::cerr << "SIDE_DIAG " << diagnostic.code << " "
                          << diagnostic.message << "\n";
            }
        }
        expect(ok, "side-effect preservation pipeline verification");
        bool call_preserved = false;
        bool local_put_preserved = false;
        for (const auto& instruction :
             module.functions[0].blocks[0].instructions) {
            call_preserved |= instruction.opcode == bhasa::IrOpcode::DeedCall;
            local_put_preserved |=
                instruction.opcode == bhasa::IrOpcode::LocalPut;
        }
        expect(call_preserved, "deed call side effect preserved");
        expect(local_put_preserved, "local write side effect preserved");
    }

    {
        bhasa::IrModule module;
        module.module_name = "";
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(!ok, "invalid IR rejected before optimization");
        expect(!diagnostics.empty(), "invalid IR diagnostics produced");
    }

    {
        bhasa::IrModule module = arithmetic_module();
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O0, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(ok, "O0 leaves IR verified");
        expect(pipeline.applied_passes().empty(), "O0 applies no passes");
        expect(stats.total() == 0, "O0 makes no changes");
    }

    {
        bhasa::IrModule module = arithmetic_module();
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O1, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(ok, "O1 pipeline verification");
        expect(pipeline.applied_passes().size() == 9,
               "O1 applies nine passes");
    }

    {
        bhasa::IrModule module;
        module.module_name = "cse";
        bhasa::IrFunction function;
        function.name = "main";
        function.result_type = bhasa::BType::primitive("Integer");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        bhasa::IrValue a = reg(1, bhasa::BType::primitive("Integer"));
        bhasa::IrValue b = reg(2, bhasa::BType::primitive("Integer"));
        bhasa::IrValue c = reg(3, bhasa::BType::primitive("Integer"));
        bhasa::IrValue d = reg(4, bhasa::BType::primitive("Integer"));
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal",
            {constant("4", bhasa::BType::primitive("Integer"))}, a, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal",
            {constant("5", bhasa::BType::primitive("Integer"))}, b, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::Arithmetic, "+", {a, b}, c, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::Arithmetic, "+", {a, b}, d, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::YieldResult, "yield", {d},
            reg(5, bhasa::BType::primitive("Integer")), block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(ok, "CSE pipeline verification");
        expect(stats.common_subexpressions_removed >= 1 ||
               stats.constant_folded >= 1,
               "common subexpression or folded equivalent removed");
    }

    {
        bhasa::IrModule module;
        module.module_name = "copy";
        bhasa::IrFunction function;
        function.name = "main";
        function.result_type = bhasa::BType::primitive("Void");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        bhasa::IrValue original =
            reg(1, bhasa::BType::primitive("Integer"));
        bhasa::IrValue copy =
            reg(2, bhasa::BType::primitive("Integer"));
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal",
            {constant("11", bhasa::BType::primitive("Integer"))},
            original, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::CopyValue, "copy", {original},
            copy, block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            reg(3, bhasa::BType::primitive("Void")), block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(ok, "copy propagation pipeline verification");
        expect(stats.copies_propagated >= 1 ||
               stats.redundant_instructions_removed >= 1,
               "copy propagation or redundant copy removal demonstrated");
    }

    {
        bhasa::IrModule module;
        module.module_name = "dce";
        bhasa::IrFunction function;
        function.name = "main";
        function.result_type = bhasa::BType::primitive("Void");
        bhasa::IrBlock block;
        block.name = "entry";
        block.span = {0, 1, 1, 1};
        block.instructions.push_back({
            bhasa::IrOpcode::MarkConst, "literal",
            {constant("99", bhasa::BType::primitive("Integer"))},
            reg(1, bhasa::BType::primitive("Integer")), block.span
        });
        block.instructions.push_back({
            bhasa::IrOpcode::ReturnVoid, "finish", {},
            reg(2, bhasa::BType::primitive("Void")), block.span
        });
        function.blocks.push_back(block);
        module.functions.push_back(function);
        bhasa::OptimizationPipeline pipeline(
            bhasa::OptimizationLevel::O2, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        bool ok = pipeline.run(module, diagnostics, stats);
        expect(ok, "DCE pipeline verification");
        expect(stats.dead_instructions_removed >= 1,
               "dead value instruction elimination demonstration");
    }

    std::cout << "Optimizer failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
