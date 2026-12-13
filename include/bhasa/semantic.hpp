#pragma once

#include "ast.hpp"
#include "diagnostic.hpp"
#include "source_reader.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace bhasa {

enum class SymbolKind {
    Variable,
    FixedVariable,
    Parameter,
    Deed,
    Record,
    Kind,
    ImportedModule,
    ImportedName
};

struct Symbol {
    std::string name;
    SymbolKind kind;
    std::string type_name;
    std::vector<std::string> parameter_types;
    SourceSpan span;
    bool mutable_value = false;
};

class Scope {
public:
    explicit Scope(Scope* parent = nullptr);

    bool declare(const Symbol& symbol);
    Symbol* resolve(const std::string& name);
    const Symbol* resolve(const std::string& name) const;
    Scope* parent();
    std::size_t depth() const;

private:
    Scope* parent_;
    std::unordered_map<std::string, Symbol> symbols_;
};

class SemanticAnalyzer {
public:
    SemanticAnalyzer(SourceText source, const ModuleDocument& module);

    bool analyze();
    const std::vector<Diagnostic>& diagnostics() const;
    const Scope& root_scope() const;

private:
    SourceText source_;
    const ModuleDocument& module_;
    Scope root_;
    Scope* current_;
    std::vector<Diagnostic> diagnostics_;
    bool inside_deed_ = false;
    bool inside_loop_ = false;
    bool current_deed_has_return_type_ = false;
    std::string current_deed_return_type_;

    void add_error(const SourceSpan& span, const std::string& code,
                   const std::string& message);
    void declaration_pass();
    void resolution_pass();
    void analyze_declaration(const AstNode& declaration);
    void analyze_band(Band& band, bool deed_scope);
    void analyze_statement(Statement& statement);
    std::string analyze_expression(Expression& expression);

    std::string type_name(const TypeNode& type) const;
    bool validate_type(const TypeNode& type, const SourceSpan& span);
    void declare_core_types();
    bool is_known_type(const std::string& name) const;

    Scope* enter_scope();
    void leave_scope(Scope* scope);
};

} // namespace bhasa
