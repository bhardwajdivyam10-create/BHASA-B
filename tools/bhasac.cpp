#include "bhasa/lexer.hpp"
#include "bhasa/parser.hpp"
#include "bhasa/semantic.hpp"
#include "bhasa/types.hpp"
#include "bhasa/ir.hpp"
#include "bhasa/optimizer.hpp"
#include "bhasa/bytecode.hpp"

#include <iostream>
#include <memory>
#include <sstream>
#include <vector>

int main(int argc, char** argv) {
    if (argc == 2 &&
        (std::string(argv[1]) == "--version" ||
         std::string(argv[1]) == "version")) {
        std::cout << "BHASA B v0.1.0 Preview\n";
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: bhasac lex <file.bhasa>\n";
        return 2;
    }

    std::string command = argv[1];
    if (command == "compile" || command == "emit" ||
        command == "disasm") {
        if (command == "disasm") {
            if (argc != 3) {
                std::cerr << "usage: bhasac disasm <file.bbc>\n";
                return 2;
            }
            bhasa::BbcModule module;
            std::string error;
            if (!bhasa::deserialize_bbc(argv[2], module, error)) {
                std::cerr << "bytecode: " << error << "\n";
                return 1;
            }
            bhasa::SourceText source =
                bhasa::read_source_text(argv[2], "");
            auto diagnostics =
                bhasa::BytecodeVerifier::verify(module, source);
            if (!diagnostics.empty()) {
                for (const auto& diagnostic : diagnostics) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            std::cout << bhasa::disassemble_bbc(module);
            return 0;
        }
        if (argc != 3) {
            std::cerr << "usage: bhasac " << command << " <file.bhasa>\n";
            return 2;
        }
        try {
            bhasa::SourceText source = bhasa::read_source_file(argv[2]);
            bhasa::Lexer lexer(source);
            bhasa::Parser parser(source, lexer.scan());
            auto ast = parser.parse();
            if (!lexer.diagnostics().empty()) {
                for (const auto& diagnostic : lexer.diagnostics()) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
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
            std::vector<bhasa::Diagnostic> optimizer_diagnostics;
            bhasa::OptimizationStats stats;
            if (!optimizer.run(ir, optimizer_diagnostics, stats)) {
                for (const auto& diagnostic : optimizer_diagnostics) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            bhasa::BytecodeLowerer bytecode_lowerer(source, ir);
            bhasa::BbcModule bytecode = bytecode_lowerer.lower();
            if (!bytecode_lowerer.diagnostics().empty()) {
                for (const auto& diagnostic : bytecode_lowerer.diagnostics()) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            auto bytecode_diagnostics =
                bhasa::BytecodeVerifier::verify(bytecode, source);
            if (!bytecode_diagnostics.empty()) {
                for (const auto& diagnostic : bytecode_diagnostics) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            if (command == "emit") {
                std::cout << bytecode_lowerer.disassemble();
                return 0;
            }
            std::string output_path = argv[2];
            std::string::size_type dot = output_path.find_last_of('.');
            if (dot != std::string::npos) output_path.erase(dot);
            output_path += ".bbc";
            std::string error;
            if (!bhasa::serialize_bbc(bytecode, output_path, error)) {
                std::cerr << "bytecode: " << error << "\n";
                return 1;
            }
            std::cout << "compiled " << argv[2] << " -> " << output_path << "\n";
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "source: " << error.what() << "\n";
            return 1;
        }
    }
    if (command == "optimize") {
        if (argc != 4) {
            std::cerr << "usage: bhasac optimize <file.bhasa> <O0|O1|O2>\n";
            return 2;
        }
        bhasa::OptimizationLevel level = bhasa::OptimizationLevel::O1;
        std::string level_text = argv[3];
        if (level_text == "O0") level = bhasa::OptimizationLevel::O0;
        else if (level_text == "O2") level = bhasa::OptimizationLevel::O2;
        else if (level_text != "O1") {
            std::cerr << "unknown optimization level: " << level_text << "\n";
            return 2;
        }
        try {
            bhasa::SourceText source = bhasa::read_source_file(argv[2]);
            bhasa::Lexer lexer(source);
            bhasa::Parser parser(source, lexer.scan());
            auto ast = parser.parse();
            bhasa::IrLowerer lowerer(source, *ast);
            bhasa::IrModule ir = lowerer.lower();
            bhasa::OptimizationPipeline pipeline(level, source);
            std::vector<bhasa::Diagnostic> diagnostics;
            bhasa::OptimizationStats stats;
            if (!pipeline.run(ir, diagnostics, stats)) {
                for (const auto& diagnostic : diagnostics) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            std::ostringstream output;
            output << "optimization: " << level_text << "\n";
            output << "passes: ";
            const auto& passes = pipeline.applied_passes();
            for (std::size_t i = 0; i < passes.size(); ++i) {
                if (i != 0) output << ", ";
                output << passes[i];
            }
            output << "\n";
            output << "changes: " << stats.total() << "\n";
            std::cout << output.str();
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "source: " << error.what() << "\n";
            return 1;
        }
    }
    if (command == "ir") {
        if (argc != 3) {
            std::cerr << "usage: bhasac ir <file.bhasa>\n";
            return 2;
        }
        try {
            bhasa::SourceText source = bhasa::read_source_file(argv[2]);
            bhasa::Lexer lexer(source);
            std::vector<bhasa::Token> tokens = lexer.scan();
            bhasa::Parser parser(source, std::move(tokens));
            std::unique_ptr<bhasa::ModuleDocument> ast = parser.parse();
            if (!lexer.diagnostics().empty() || !parser.diagnostics().empty()) return 1;
            bhasa::IrLowerer lowerer(source, *ast);
            bhasa::IrModule ir = lowerer.lower();
            auto errors = bhasa::IrVerifier::verify(ir, source);
            for (const bhasa::Diagnostic& diagnostic : errors) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            if (!errors.empty()) return 1;
            std::cout << lowerer.print();
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "source: " << error.what() << "\n";
            return 1;
        }
    }
    if (command == "typecheck") {
        if (argc != 3) {
            std::cerr << "usage: bhasac typecheck <file.bhasa>\n";
            return 2;
        }
        try {
            bhasa::SourceText source = bhasa::read_source_file(argv[2]);
            bhasa::Lexer lexer(source);
            std::vector<bhasa::Token> tokens = lexer.scan();
            bhasa::Parser parser(source, std::move(tokens));
            std::unique_ptr<bhasa::ModuleDocument> ast = parser.parse();
            if (!lexer.diagnostics().empty() || !parser.diagnostics().empty()) return 1;
            bhasa::SemanticAnalyzer semantic(source, *ast);
            if (!semantic.analyze()) {
                for (const bhasa::Diagnostic& diagnostic : semantic.diagnostics()) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            bhasa::TypeChecker types(source, *ast);
            bool valid = types.check();
            for (const bhasa::Diagnostic& diagnostic : types.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            if (valid) std::cout << "types: valid module " << ast->module_name << "\n";
            return valid ? 0 : 1;
        } catch (const std::exception& error) {
            std::cerr << "source: " << error.what() << "\n";
            return 1;
        }
    }
    if (command == "check") {
        if (argc != 3) {
            std::cerr << "usage: bhasac check <file.bhasa>\n";
            return 2;
        }
        try {
            bhasa::SourceText source = bhasa::read_source_file(argv[2]);
            bhasa::Lexer lexer(source);
            std::vector<bhasa::Token> tokens = lexer.scan();
            if (!lexer.diagnostics().empty()) {
                for (const bhasa::Diagnostic& diagnostic : lexer.diagnostics()) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            bhasa::Parser parser(source, std::move(tokens));
            std::unique_ptr<bhasa::ModuleDocument> ast = parser.parse();
            if (!parser.diagnostics().empty()) {
                for (const bhasa::Diagnostic& diagnostic : parser.diagnostics()) {
                    std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                              << diagnostic.column << ": " << diagnostic.code
                              << ": " << diagnostic.message << "\n";
                }
                return 1;
            }
            bhasa::SemanticAnalyzer semantic(source, *ast);
            bool valid = semantic.analyze();
            for (const bhasa::Diagnostic& diagnostic : semantic.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            if (valid) {
                std::cout << "semantic: valid module " << ast->module_name << "\n";
            }
            return valid ? 0 : 1;
        } catch (const std::exception& error) {
            std::cerr << "source: " << error.what() << "\n";
            return 1;
        }
    }
    if (command == "parse") {
        if (argc != 3) {
            std::cerr << "usage: bhasac parse <file.bhasa>\n";
            return 2;
        }
        try {
            bhasa::SourceText source = bhasa::read_source_file(argv[2]);
            bhasa::Lexer lexer(source);
            std::vector<bhasa::Token> tokens = lexer.scan();
            for (const bhasa::Diagnostic& diagnostic : lexer.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            bhasa::Parser parser(source, std::move(tokens));
            std::unique_ptr<bhasa::ModuleDocument> ast = parser.parse();
            for (const bhasa::Diagnostic& diagnostic : parser.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            if (!lexer.diagnostics().empty() || !parser.diagnostics().empty()) return 1;
            std::cout << "module " << ast->module_name
                      << ": " << ast->declarations.size() << " declarations\n";
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "source: " << error.what() << "\n";
            return 1;
        }
    }
    if (command == "lex") {
        if (argc != 3) {
            std::cerr << "usage: bhasac lex <file.bhasa>\n";
            return 2;
        }
        try {
            bhasa::SourceText source = bhasa::read_source_file(argv[2]);
            bhasa::Lexer lexer(source);
            std::vector<bhasa::Token> tokens = lexer.scan();
            for (const bhasa::Token& token : tokens) {
                std::cout << bhasa::token_kind_name(token.kind)
                          << " " << token.line << ":" << token.column
                          << " " << token.text << "\n";
            }
            for (const bhasa::Diagnostic& diagnostic : lexer.diagnostics()) {
                std::cerr << diagnostic.path << ":" << diagnostic.line << ":"
                          << diagnostic.column << ": " << diagnostic.code
                          << ": " << diagnostic.message << "\n";
            }
            return lexer.diagnostics().empty() ? 0 : 1;
        } catch (const std::exception& error) {
            std::cerr << "source: " << error.what() << "\n";
            return 1;
        }
    }

    if (command == "lex-tests") {
        std::cout << "Run the lexer_tests executable or ctest --test-dir build\n";
        return 0;
    }

    std::cerr << "unknown command: " << command << "\n";
    return 2;
}
