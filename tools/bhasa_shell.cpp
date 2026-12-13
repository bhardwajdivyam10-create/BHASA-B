#include "bhasa/bytecode.hpp"
#include "bhasa/ir.hpp"
#include "bhasa/lexer.hpp"
#include "bhasa/optimizer.hpp"
#include "bhasa/parser.hpp"
#include "bhasa/semantic.hpp"
#include "bhasa/types.hpp"
#include "bhasa/vm.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
void print_diagnostics(const std::vector<bhasa::Diagnostic>& diagnostics) {
    for (const auto& d : diagnostics)
        std::cerr << d.path << ':' << d.line << ':' << d.column << ": "
                  << d.code << ": " << d.message << '\n';
}

bool build_source(const std::string& path, bhasa::SourceText& source,
                  bhasa::BbcModule& module) {
    try {
        source = bhasa::read_source_file(path);
    } catch (const std::exception& e) {
        std::cerr << "source: " << e.what() << '\n';
        return false;
    }
    bhasa::Lexer lexer(source);
    auto tokens = lexer.scan();
    if (!lexer.diagnostics().empty()) {
        print_diagnostics(lexer.diagnostics());
        return false;
    }
    bhasa::Parser parser(source, std::move(tokens));
    auto ast = parser.parse();
    if (!parser.diagnostics().empty()) {
        print_diagnostics(parser.diagnostics());
        return false;
    }
    bhasa::SemanticAnalyzer semantic(source, *ast);
    if (!semantic.analyze()) {
        print_diagnostics(semantic.diagnostics());
        return false;
    }
    bhasa::TypeChecker types(source, *ast);
    if (!types.check()) {
        print_diagnostics(types.diagnostics());
        return false;
    }
    bhasa::IrLowerer lowerer(source, *ast);
    auto ir = lowerer.lower();
    bhasa::OptimizationPipeline optimizer(bhasa::OptimizationLevel::O1, source);
    std::vector<bhasa::Diagnostic> diagnostics;
    bhasa::OptimizationStats stats;
    if (!optimizer.run(ir, diagnostics, stats)) {
        print_diagnostics(diagnostics);
        return false;
    }
    bhasa::BytecodeLowerer bytecode_lowerer(source, ir);
    module = bytecode_lowerer.lower();
    if (!bytecode_lowerer.diagnostics().empty()) {
        print_diagnostics(bytecode_lowerer.diagnostics());
        return false;
    }
    diagnostics = bhasa::BytecodeVerifier::verify(module, source);
    if (!diagnostics.empty()) {
        print_diagnostics(diagnostics);
        return false;
    }
    return true;
}

int run_file(const std::string& path, bool compile_only) {
    bhasa::SourceText source;
    bhasa::BbcModule module;
    if (!build_source(path, source, module)) return 1;
    if (compile_only) {
        fs::path output(path);
        output.replace_extension(".bbc");
        std::string error;
        if (!bhasa::serialize_bbc(module, output.string(), error)) {
            std::cerr << "bytecode: " << error << '\n';
            return 1;
        }
        std::cout << "compiled " << path << " -> " << output.string() << '\n';
        return 0;
    }
    bhasa::Bvm vm(source, std::move(module));
    vm.set_program_arguments({path});
    if (!vm.execute_named("main")) {
        for (const auto& e : vm.errors())
            std::cerr << source.path << ':' << e.span.line << ':' << e.span.column
                      << ": " << e.code << ": " << e.message << '\n';
        return 1;
    }
    for (const auto& line : vm.output().lines) std::cout << line << '\n';
    if (auto value = vm.return_value()) {
        if (value->kind() == bhasa::VmValueKind::Integer)
            std::cout << "return " << value->as_integer() << '\n';
        else if (value->kind() == bhasa::VmValueKind::Boolean)
            std::cout << "return " << (value->as_boolean() ? "true" : "false") << '\n';
        else if (value->kind() == bhasa::VmValueKind::String)
            std::cout << "return " << value->as_string().bytes() << '\n';
    }
    return 0;
}

void help() {
    std::cout << "BHASA Shell commands\n"
              << "  help                 Show this help\n"
              << "  version              Show version\n"
              << "  pwd                  Show current directory\n"
              << "  ls [path]            List files and directories\n"
              << "  cd <path>            Change current directory\n"
              << "  run <file.bhasa>     Compile and execute a source file\n"
              << "  compile <file.bhasa> Compile to .bbc bytecode\n"
              << "  clear                Clear the terminal screen\n"
              << "  :reset               Reset REPL variables/history\n"
              << "  exit                 Exit BHASA Shell\n\n"
              << "Type BHASA statements directly, e.g. bind x: Integer <- 10\n"
              << "then: show x + 5\n";
}

int run_repl() {
    std::vector<std::string> history;
    const fs::path session_file = fs::temp_directory_path() / "bhasa_repl_session.bhasa";
    std::cout << "BHASA interactive session. Type :help for help, :reset to clear state.\n";
    std::string line;
    std::size_t displayed_lines = 0;
    while (true) {
        std::cout << (history.empty() ? "BHASA> " : "......> ") << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line.empty()) continue;
        if (line == "exit" || line == "quit" || line == ":quit") break;

        // Shell commands remain available while the interactive language session is open.
        const auto split = line.find_first_of(" \t");
        const std::string command = line.substr(0, split);
        const std::string argument = split == std::string::npos ? "" : line.substr(split + 1);
        try {
            if (command == "help" || line == ":help") { help(); continue; }
            if (command == "version") { std::cout << "BHASA Shell v0.2.0 (compiler v0.1.0)\n"; continue; }
            if (command == "pwd") { std::cout << fs::current_path().string() << '\n'; continue; }
            if (command == "cd") {
                if (argument.empty()) std::cerr << "usage: cd <path>\n";
                else fs::current_path(argument);
                continue;
            }
            if (command == "ls" || command == "dir") {
                fs::path target = argument.empty() ? fs::current_path() : fs::path(argument);
                if (!fs::exists(target)) { std::cerr << "path not found: " << target.string() << '\n'; continue; }
                for (const auto& entry : fs::directory_iterator(target))
                    std::cout << (entry.is_directory() ? "[DIR]  " : "[FILE] ")
                              << entry.path().filename().string() << '\n';
                continue;
            }
            if (command == "run" || command == "compile") {
                if (argument.empty()) std::cerr << "usage: " << command << " <file.bhasa>\n";
                else run_file(argument, command == "compile");
                continue;
            }
            if (command == "clear") {
                std::cout << "\x1b[2J\x1b[H";
                continue;
            }
        } catch (const std::exception& e) {
            std::cerr << "shell: " << e.what() << '\n';
            continue;
        }
        if (line == ":reset") { history.clear(); displayed_lines = 0; std::cout << "Session reset.\n"; continue; }
        history.push_back(line);
        {
            std::ofstream out(session_file, std::ios::binary | std::ios::trunc);
            out << "module interactive_session\nuse Core\nmain <|\n";
            for (const auto& statement : history) out << statement << '\n';
            out << "|>\n";
            if (!out) {
                std::cerr << "repl: could not write temporary session source\n";
                history.pop_back();
                continue;
            }
        }
        bhasa::SourceText source;
        bhasa::BbcModule module;
        if (!build_source(session_file.string(), source, module)) {
            history.pop_back();
            continue;
        }
        bhasa::Bvm vm(source, std::move(module));
        if (!vm.execute_named("main")) {
            for (const auto& e : vm.errors())
                std::cerr << source.path << ':' << e.span.line << ':' << e.span.column
                          << ": " << e.code << ": " << e.message << '\n';
            history.pop_back();
            continue;
        }
        const auto& output = vm.output().lines;
        // Earlier statements are replayed to reconstruct session state; only
        // print output produced by the newly entered statement.
        if (output.size() < displayed_lines) displayed_lines = 0;
        for (std::size_t i = displayed_lines; i < output.size(); ++i)
            std::cout << output[i] << '\n';
        displayed_lines = output.size();
    }
    std::error_code ec;
    fs::remove(session_file, ec);
    std::cout << "BHASA interactive session closed.\n";
    return 0;
}
}

int main(int argc, char** argv) {
    std::cout << "BHASA Shell v0.2.0\nType 'help' for commands.\n";
    if (argc == 3 && std::string(argv[1]) == "run")
        return run_file(argv[2], false);
    if (argc == 3 && std::string(argv[1]) == "compile")
        return run_file(argv[2], true);
    if (argc != 1) {
        std::cerr << "usage: bhasa-shell [run|compile] <file.bhasa>\n";
        return 2;
    }

    return run_repl();

    std::string line;
    while (true) {
        std::cout << "BHASA> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line.empty()) continue;
        const auto split = line.find_first_of(" \t");
        const std::string command = line.substr(0, split);
        const std::string argument = split == std::string::npos ? "" : line.substr(split + 1);
        try {
            if (command == "help") help();
            else if (command == "version") std::cout << "BHASA Shell v0.1.0 (compiler v0.1.0)\n";
            else if (command == "exit" || command == "quit") break;
            else if (command == "pwd") std::cout << fs::current_path().string() << '\n';
            else if (command == "cd") {
                if (argument.empty()) std::cerr << "usage: cd <path>\n";
                else fs::current_path(argument);
            } else if (command == "ls" || command == "dir") {
                fs::path target = argument.empty() ? fs::current_path() : fs::path(argument);
                if (!fs::exists(target)) { std::cerr << "path not found: " << target.string() << '\n'; continue; }
                for (const auto& entry : fs::directory_iterator(target))
                    std::cout << (entry.is_directory() ? "[DIR]  " : "[FILE] ")
                              << entry.path().filename().string() << '\n';
            } else if (command == "run" || command == "compile") {
                if (argument.empty()) std::cerr << "usage: " << command << " <file.bhasa>\n";
                else run_file(argument, command == "compile");
            } else if (command == "clear") {
#ifdef _WIN32
                std::cout << "\x1b[2J\x1b[H";
#else
                std::cout << "\x1b[2J\x1b[H";
#endif
            } else {
                std::cerr << "unknown command: " << command << " (type 'help')\n";
            }
        } catch (const std::exception& e) {
            std::cerr << "shell: " << e.what() << '\n';
        }
    }
    std::cout << "BHASA Shell closed.\n";
    return 0;
}
