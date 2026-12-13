#pragma once

#include "ast.hpp"
#include "diagnostic.hpp"
#include "source_reader.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace bhasa {

enum class TypeKind {
    Unknown,
    Integer,
    Decimal,
    Boolean,
    Character,
    String,
    Array,
    Record,
    Kind,
    Function,
    Optional,
    UserDefined,
    None,
    Void
};

struct BType {
    TypeKind kind = TypeKind::Unknown;
    std::string name;
    std::vector<BType> arguments;

    static BType primitive(const std::string& name);
    static BType array(const BType& element);
    static BType optional(const BType& element);
    static BType record(const std::string& name);
    static BType kind_type(const std::string& name);
    static BType function(std::vector<BType> parameters, BType result);
    std::string display() const;
};

struct TypeBinding {
    BType type;
    bool fixed = false;
    SourceSpan span;
};

class TypeEnvironment {
public:
    explicit TypeEnvironment(TypeEnvironment* parent = nullptr);

    bool define(const std::string& name, const TypeBinding& binding);
    const TypeBinding* lookup(const std::string& name) const;
    bool user_type_exists(const std::string& name) const;
    bool define_user_type(const std::string& name, const BType& type);

private:
    TypeEnvironment* parent_;
    std::unordered_map<std::string, TypeBinding> bindings_;
    std::unordered_map<std::string, BType> user_types_;
};

class TypeCompatibility {
public:
    static bool compatible(const BType& expected, const BType& actual);
    static bool invariant(const BType& left, const BType& right);
};

class TypeChecker {
public:
    TypeChecker(SourceText source, const ModuleDocument& module);

    bool check();
    const std::vector<Diagnostic>& diagnostics() const;

private:
    SourceText source_;
    const ModuleDocument& module_;
    TypeEnvironment root_;
    TypeEnvironment* environment_;
    std::vector<Diagnostic> diagnostics_;
    bool inside_deed_ = false;
    BType current_result_{TypeKind::Void, "Void", {}};

    void error(const SourceSpan& span, const std::string& code,
               const std::string& message);

    void initialize_types();
    BType resolve_ast_type(const TypeNode& node);
    bool ast_type_is_declared(const TypeNode& node);
    BType expression_type(Expression& expression);

    void check_declarations();
    void check_declaration(const AstNode& declaration);
    void check_band(Band& band);
    void check_statement(Statement& statement);

    BType resolve_record_member(const BType& record, const std::string& member,
                                const SourceSpan& span);
};

} // namespace bhasa
