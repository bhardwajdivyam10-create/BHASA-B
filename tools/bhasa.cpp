#include "bhasa/bytecode.hpp"
#include "bhasa/ir.hpp"
#include "bhasa/lexer.hpp"
#include "bhasa/optimizer.hpp"
#include "bhasa/parser.hpp"
#include "bhasa/vm.hpp"
#include "bhasa/semantic.hpp"
#include "bhasa/types.hpp"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc == 2 &&
        (std::string(argv[1]) == "--version" ||
         std::string(argv[1]) == "version")) {
        std::cout << "BHASA B v0.1.0 Preview\n";
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: bhasa run <file.bbc>\n";
        std::cerr << "       bhasa run-source <file.bhasa>\n";
        return 2;
    }

    std::string command = argv[1];
    if (command != "run" && command != "run-source") {
        std::cerr << "unknown command: " << command << "\n";
        return 2;
    }
    if (argc != 3) {
        std::cerr << "usage: bhasa " << command << " <file>\n";
        return 2;
    }

    bhasa::SourceText source;
    bhasa::BbcModule module;
    std::string error;

    if (command == "run") {
        if (!bhasa::load_verified_bbc(argv[2], module, error)) {
            std::cerr << "runtime: " << error << "\n";
            return 1;
        }
        source = bhasa::read_source_text(argv[2], "");
    } else {
        try {
            source = bhasa::read_source_file(argv[2]);
        } catch (const std::exception& exception) {
            std::cerr << "source: " << exception.what() << "\n";
            return 1;
        }
        bhasa::Lexer lexer(source);
        std::vector<bhasa::Token> tokens = lexer.scan();
        bhasa::Parser parser(source, std::move(tokens));
        auto ast = parser.parse();
        if (!lexer.diagnostics().empty()) {
            std::cerr << "lexer failed\n";
            return 1;
        }
        if (!parser.diagnostics().empty()) {
            for (const auto& diagnostic : parser.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            return 1;
        }
        bhasa::SemanticAnalyzer semantic(source, *ast);
        if (!semantic.analyze()) {
            for (const auto& diagnostic : semantic.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            return 1;
        }
        bhasa::TypeChecker types(source, *ast);
        if (!types.check()) {
            for (const auto& diagnostic : types.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            return 1;
        }
        bhasa::IrLowerer lowerer(source, *ast);
        bhasa::IrModule ir = lowerer.lower();
        bhasa::OptimizationPipeline optimizer(
            bhasa::OptimizationLevel::O1, source);
        std::vector<bhasa::Diagnostic> diagnostics;
        bhasa::OptimizationStats stats;
        if (!optimizer.run(ir, diagnostics, stats)) {
            for (const auto& diagnostic : diagnostics) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            return 1;
        }
        bhasa::BytecodeLowerer bytecode_lowerer(source, ir);
        module = bytecode_lowerer.lower();
        if (!bytecode_lowerer.diagnostics().empty()) {
            for (const auto& diagnostic : bytecode_lowerer.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            return 1;
        }
    }

    bhasa::Bvm vm(source, std::move(module));
    vm.set_program_arguments({argv[2]});
    if (!vm.execute_named("main")) {
        for (const auto& vm_error : vm.errors()) {
            std::cerr << source.path << ":" << vm_error.span.line << ":"
                      << vm_error.span.column << ": "
                      << vm_error.code << ": " << vm_error.message << "\n";
        }
        return 1;
    }
    for (const auto& line : vm.output().lines) {
        std::cout << line << "\n";
    }
    if (vm.return_value()) {
        const bhasa::VmValue& value = *vm.return_value();
        if (value.kind() == bhasa::VmValueKind::Integer) {
            std::cout << "return " << value.as_integer() << "\n";
        } else if (value.kind() == bhasa::VmValueKind::Boolean) {
            std::cout << "return "
                      << (value.as_boolean() ? "true" : "false") << "\n";
        } else if (value.kind() == bhasa::VmValueKind::String) {
            std::cout << "return " << value.as_string().bytes() << "\n";
        }
    }
    return 0;
}
