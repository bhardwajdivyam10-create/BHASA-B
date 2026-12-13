#include "bhasa/semantic.hpp"
#include "bhasa/runtime.hpp"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace bhasa {

namespace {
const std::unordered_set<std::string> built_in_modules = {
    "Core", "Math", "Text", "Collections", "Filesystem",
    "Time", "Random", "System", "Testing"
};

bool is_arithmetic(const std::string& type) {
    return type == "Integer" || type == "Decimal";
}

std::string native_result_type(const std::string& name) {
    if (name == "text_length" || name == "text_find" ||
        name == "array_size" || name == "array_index_of" ||
        name == "collection_length") return "Integer";
    if (name == "text_slice") return "String";
    if (name == "map_contains" || name == "set_contains" ||
        name == "map_remove" || name == "set_remove" ||
        name == "array_contains") return "Boolean";
    if (name == "map_new") return "Map<Unknown,Unknown>";
    if (name == "set_new") return "Set<Unknown>";
    if (name == "map_get" || name == "collection_at" ||
        name == "array_remove" || name == "array_copy" ||
        name == "map_keys" || name == "map_copy" ||
        name == "set_items" || name == "set_copy") return "<unknown>";
    if (name == "println" || name == "print" || name == "random_seed" ||
        name == "fs_write" || name == "fs_append" || name == "test_register" ||
        name == "test_report" || name == "raise_error" ||
        name == "math_floor" || name == "math_ceil" || name == "math_round") {
        return name == "math_floor" || name == "math_ceil" ||
               name == "math_round" ? "Integer" : "Void";
    }
    if (name == "input" || name == "type_name" || name == "to_string" ||
        name == "text_replace" || name == "text_trim" || name == "text_upper" ||
        name == "text_lower" || name == "system_platform" ||
        name == "system_environment" || name == "system_runtime" ||
        name == "time_format" || name == "fs_read" || name == "fs_base_name" ||
        name == "fs_dir_name") return "String";
    if (name == "to_decimal" || name == "math_pi" || name == "math_sqrt" ||
        name == "math_sin" || name == "math_cos" || name == "math_tan" ||
        name == "math_log" || name == "math_exp" || name == "random_decimal" ||
        name == "time_steady" || name == "time_from_millis") return "Decimal";
    if (name == "to_integer" || name == "math_abs" || name == "math_min" ||
        name == "math_max" || name == "time_now" ||
        name == "random_integer" || name == "text_join") {
        return name == "text_join" ? "String" : "<unknown>";
    }
    if (name == "text_split" || name == "map_keys_all" ||
        name == "map_values_all" || name == "set_items_all" ||
        name == "array_sort" || name == "fs_list") return "Array<Unknown>";
    if (name == "text_contains" || name == "collection_equals" ||
        name == "fs_exists" || name == "random_boolean" ||
        name == "math_is_finite" || name == "math_is_integer" ||
        name == "test_run") return "Boolean";
    if (name == "system_arguments") return "Array<String>";
    return "Void";
}

std::vector<std::string> generic_arguments(const std::string& type,
                                           std::size_t open) {
    std::vector<std::string> arguments;
    std::size_t start = open + 1;
    std::size_t depth = 0;
    for (std::size_t i = start; i < type.size(); ++i) {
        if (type[i] == '<') {
            ++depth;
        } else if (type[i] == '>') {
            if (depth == 0) {
                arguments.push_back(type.substr(start, i - start));
                break;
            }
            --depth;
        } else if (type[i] == ',' && depth == 0) {
            arguments.push_back(type.substr(start, i - start));
            start = i + 1;
        }
    }
    return arguments;
}

bool semantic_type_compatible(const std::string& expected,
                              const std::string& actual) {
    if (expected == actual || expected == "<unknown>" ||
        actual == "<unknown>" || actual == "Unknown") {
        return true;
    }
    const std::size_t expected_open = expected.find('<');
    const std::size_t actual_open = actual.find('<');
    const std::string expected_name =
        expected.substr(0, expected_open);
    const std::string actual_name = actual.substr(0, actual_open);
    if (expected_name != actual_name) return false;
    if (expected_open == std::string::npos) return true;
    if (actual_open == std::string::npos) return false;
    const auto expected_arguments =
        generic_arguments(expected, expected_open);
    const auto actual_arguments = generic_arguments(actual, actual_open);
    if (expected_arguments.size() != actual_arguments.size()) return false;
    for (std::size_t i = 0; i < expected_arguments.size(); ++i) {
        if (!semantic_type_compatible(expected_arguments[i],
                                      actual_arguments[i])) {
            return false;
        }
    }
    return true;
}
}

Scope::Scope(Scope* parent) : parent_(parent) {}

bool Scope::declare(const Symbol& symbol) {
    if (symbols_.find(symbol.name) != symbols_.end()) return false;
    symbols_.emplace(symbol.name, symbol);
    return true;
}

Symbol* Scope::resolve(const std::string& name) {
    for (Scope* scope = this; scope; scope = scope->parent_) {
        auto found = scope->symbols_.find(name);
        if (found != scope->symbols_.end()) return &found->second;
    }
    return nullptr;
}

const Symbol* Scope::resolve(const std::string& name) const {
    for (const Scope* scope = this; scope; scope = scope->parent_) {
        auto found = scope->symbols_.find(name);
        if (found != scope->symbols_.end()) return &found->second;
    }
    return nullptr;
}

Scope* Scope::parent() { return parent_; }

std::size_t Scope::depth() const {
    std::size_t depth = 0;
    for (const Scope* scope = parent_; scope; scope = scope->parent_) ++depth;
    return depth;
}

SemanticAnalyzer::SemanticAnalyzer(SourceText source, const ModuleDocument& module)
    : source_(std::move(source)), module_(module), root_(nullptr), current_(&root_) {}

bool SemanticAnalyzer::analyze() {
    declare_core_types();
    declaration_pass();
    resolution_pass();
    return diagnostics_.empty();
}

const std::vector<Diagnostic>& SemanticAnalyzer::diagnostics() const {
    return diagnostics_;
}

const Scope& SemanticAnalyzer::root_scope() const { return root_; }

void SemanticAnalyzer::add_error(const SourceSpan& span, const std::string& code,
                                 const std::string& message) {
    diagnostics_.push_back({
        Severity::Error, "semantic", code, message, source_.path,
        span.line, span.column, span.length == 0 ? 1 : span.length
    });
}

void SemanticAnalyzer::declare_core_types() {
    for (const std::string& name :
         {"Integer", "Decimal", "Boolean", "Character", "String",
          "Array", "Record", "Function", "Void", "Maybe", "Seq",
          "Map", "Set", "relay", "channel"}) {
        root_.declare(Symbol{name, SymbolKind::Kind, name, {}, {}, false});
    }
    root_.declare(Symbol{
        "present", SymbolKind::Deed, "Maybe", {"Unknown"}, {}, false
    });
}

bool SemanticAnalyzer::is_known_type(const std::string& name) const {
    return root_.resolve(name) != nullptr;
}

std::string SemanticAnalyzer::type_name(const TypeNode& type) const {
    if (type.arguments.empty()) {
        return type.name + (type.optional ? "?" : "");
    }
    std::string name = type.name + "<";
    for (std::size_t i = 0; i < type.arguments.size(); ++i) {
        if (i != 0) name += ",";
        name += type_name(*type.arguments[i]);
    }
    name += ">";
    return name + (type.optional ? "?" : "");
}

bool SemanticAnalyzer::validate_type(const TypeNode& type, const SourceSpan& span) {
    if (!is_known_type(type.name)) {
        add_error(span, "B3005", "unknown type '" + type.name + "'");
        return false;
    }
    for (const auto& argument : type.arguments) {
        validate_type(*argument, argument->span);
    }
    return true;
}

Scope* SemanticAnalyzer::enter_scope() {
    return new Scope(current_);
}

void SemanticAnalyzer::leave_scope(Scope* scope) {
    Scope* parent = scope->parent();
    current_ = parent;
    delete scope;
}

void SemanticAnalyzer::declaration_pass() {
    if (module_.module_name.empty()) {
        add_error(module_.span, "B3001", "module declaration is required");
    }

    for (const auto& import : module_.imports) {
        std::string name = import.module_name;
        if (!name.empty() && name.back() == '.') name.pop_back();
        if (built_in_modules.find(name) == built_in_modules.end()) {
            add_error(import.span, "B3003", "unknown module '" + name + "'");
        } else if (!root_.declare(Symbol{
                name, SymbolKind::ImportedModule, "Module", {}, import.span, false})) {
            add_error(import.span, "B3004", "duplicate module import '" + name + "'");
        }
        for (const auto& imported_name : import.names) {
            if (!root_.declare(Symbol{
                    imported_name, SymbolKind::ImportedName,
                    "<unknown>", {}, import.span, false})) {
                add_error(import.span, "B3004",
                          "duplicate imported name '" + imported_name + "'");
            }
        }
    }

    for (const auto& declaration : module_.declarations) {
        if (auto record = dynamic_cast<const RecordDeclaration*>(declaration.get())) {
            if (!record->name.empty() &&
                !root_.declare(Symbol{
                    record->name, SymbolKind::Record, record->name,
                    {}, record->span, false})) {
                add_error(record->span, "B3011",
                          "duplicate record '" + record->name + "'");
            }
        } else if (auto kind = dynamic_cast<const KindDeclaration*>(declaration.get())) {
            if (!kind->name.empty() &&
                !root_.declare(Symbol{
                    kind->name, SymbolKind::Kind, kind->name,
                    {}, kind->span, false})) {
                add_error(kind->span, "B3013",
                          "duplicate kind '" + kind->name + "'");
            }
        } else if (auto deed = dynamic_cast<const DeedDeclaration*>(declaration.get())) {
            std::vector<std::string> parameters;
            for (const auto& parameter : deed->parameters) {
                parameters.push_back(parameter.type
                    ? type_name(*parameter.type) : "<invalid>");
            }
            if (!deed->name.empty() &&
                !root_.declare(Symbol{
                    deed->name, SymbolKind::Deed,
                    deed->return_type ? type_name(*deed->return_type) : "Void",
                    parameters, deed->span, false})) {
                add_error(deed->span, "B3021",
                          "duplicate deed '" + deed->name + "'");
            }
        } else if (auto bind = dynamic_cast<const BindDeclaration*>(declaration.get())) {
            if (!bind->name.empty() &&
                !root_.declare(Symbol{
                    bind->name,
                    bind->fixed ? SymbolKind::FixedVariable : SymbolKind::Variable,
                    bind->type ? type_name(*bind->type) : "<unknown>",
                    {}, bind->span, !bind->fixed})) {
                add_error(bind->span, "B3031",
                          "duplicate binding '" + bind->name + "'");
            }
        }
    }
}

void SemanticAnalyzer::resolution_pass() {
    for (const auto& declaration : module_.declarations) {
        analyze_declaration(*declaration);
    }
}

void SemanticAnalyzer::analyze_declaration(const AstNode& declaration) {
    if (auto record = dynamic_cast<const RecordDeclaration*>(&declaration)) {
        std::unordered_set<std::string> fields;
        for (const auto& field : record->fields) {
            if (!fields.insert(field.name).second) {
                add_error(field.span, "B3014",
                          "duplicate record field '" + field.name + "'");
            }
            if (field.type) validate_type(*field.type, field.span);
        }
    } else if (auto kind = dynamic_cast<const KindDeclaration*>(&declaration)) {
        std::unordered_set<std::string> parameters;
        for (const auto& parameter : kind->parameters) {
            if (!parameters.insert(parameter).second) {
                add_error(kind->span, "B3015",
                          "duplicate generic parameter '" + parameter + "'");
            }
        }
    } else if (auto deed = dynamic_cast<const DeedDeclaration*>(&declaration)) {
        if (deed->return_type) {
            validate_type(*deed->return_type, deed->span);
        }
        Scope* deed_scope = enter_scope();
        current_ = deed_scope;
        std::unordered_set<std::string> parameters;
        inside_deed_ = true;
        current_deed_has_return_type_ = deed->return_type != nullptr;
        current_deed_return_type_ =
            deed->return_type ? type_name(*deed->return_type) : "Void";

        for (const auto& parameter : deed->parameters) {
            if (!parameters.insert(parameter.name).second) {
                add_error(parameter.span, "B3022",
                          "duplicate parameter '" + parameter.name + "'");
            }
            if (!parameter.type) {
                add_error(parameter.span, "B3023",
                          "parameter '" + parameter.name + "' has no type");
            } else {
                validate_type(*parameter.type, parameter.span);
            }
            deed_scope->declare(Symbol{
                parameter.name, SymbolKind::Parameter,
                parameter.type ? type_name(*parameter.type) : "<invalid>",
                {}, parameter.span, false
            });
        }
        if (deed->body) analyze_band(*deed->body, true);
        leave_scope(deed_scope);
        inside_deed_ = false;
    } else if (auto bind = dynamic_cast<const BindDeclaration*>(&declaration)) {
        if (bind->type) validate_type(*bind->type, bind->span);
        if (bind->value) {
            std::string value_type = analyze_expression(*bind->value);
            if (bind->type && value_type != "<unknown>" &&
                bind->type->name != "<invalid>" &&
                !semantic_type_compatible(type_name(*bind->type), value_type) &&
                !(bind->type->optional && value_type == "None")) {
                add_error(bind->span, "B3032",
                          "binding type '" + type_name(*bind->type) +
                          "' does not match expression type '" +
                          value_type + "'");
            }
        }
    } else if (auto entry = dynamic_cast<const EntryDeclaration*>(&declaration)) {
        if (entry->body) analyze_band(*entry->body, false);
    }
}

void SemanticAnalyzer::analyze_band(Band& band, bool deed_scope) {
    (void)deed_scope;
    Scope* band_scope = enter_scope();
    current_ = band_scope;
    for (auto& statement : band.statements) {
        analyze_statement(*statement);
    }
    leave_scope(band_scope);
}

void SemanticAnalyzer::analyze_statement(Statement& statement) {
    if (auto bind = dynamic_cast<BindStatement*>(&statement)) {
        if (!bind->name.empty() &&
            !current_->declare(Symbol{
                bind->name,
                bind->fixed ? SymbolKind::FixedVariable : SymbolKind::Variable,
                bind->type ? type_name(*bind->type) : "<unknown>",
                {}, bind->span, !bind->fixed})) {
            add_error(bind->span, "B3041",
                      "duplicate binding '" + bind->name + "'");
        }
        if (bind->type) validate_type(*bind->type, bind->span);
        if (bind->value) {
            std::string value_type = analyze_expression(*bind->value);
            if (bind->type && value_type != "<unknown>" &&
                bind->type->name != "<invalid>" &&
                !semantic_type_compatible(type_name(*bind->type), value_type) &&
                !(bind->type->optional && value_type == "None")) {
                add_error(bind->span, "B3042",
                          "binding type '" + type_name(*bind->type) +
                          "' does not match expression type '" +
                          value_type + "'");
            }
        }
    } else if (auto yield = dynamic_cast<YieldStatement*>(&statement)) {
        if (!inside_deed_) {
            add_error(yield->span, "B3050", "yield is only valid inside a deed");
        }
        if (yield->value) {
            std::string type = analyze_expression(*yield->value);
            if (inside_deed_ && current_deed_has_return_type_ &&
                type != "<unknown>" && type != "None" &&
                type != current_deed_return_type_) {
                add_error(yield->span, "B3051",
                          "yield type '" + type +
                          "' does not match deed return type '" +
                          current_deed_return_type_ + "'");
            }
        }
    } else if (auto ret = dynamic_cast<ReturnStatement*>(&statement)) {
        if (!inside_deed_) {
            add_error(ret->span, "B3052", "return is only valid inside a deed");
        }
        if (ret->value) analyze_expression(*ret->value);
    } else if (auto throw_statement = dynamic_cast<ThrowStatement*>(&statement)) {
        if (throw_statement->value) analyze_expression(*throw_statement->value);
    } else if (auto show = dynamic_cast<ShowStatement*>(&statement)) {
        if (show->value) analyze_expression(*show->value);
    } else if (auto when = dynamic_cast<WhenStatement*>(&statement)) {
        if (when->condition) {
            std::string type = analyze_expression(*when->condition);
            if (type != "<unknown>" && type != "Boolean") {
                add_error(when->span, "B3060", "when condition must be Boolean");
            }
        }
        if (when->then_band) analyze_band(*when->then_band, true);
        if (when->otherwise_band) analyze_band(*when->otherwise_band, true);
    } else if (auto repeat = dynamic_cast<RepeatStatement*>(&statement)) {
        if (repeat->count) {
            std::string type = analyze_expression(*repeat->count);
            if (type != "<unknown>" && type != "Integer") {
                add_error(repeat->span, "B3061", "repeat count must be Integer");
            }
        }
        if (repeat->body) analyze_band(*repeat->body, true);
    } else if (auto while_statement = dynamic_cast<WhileStatement*>(&statement)) {
        if (while_statement->condition) {
            std::string type = analyze_expression(*while_statement->condition);
            if (type != "<unknown>" && type != "Boolean") {
                add_error(while_statement->span, "B3062",
                          "while condition must be Boolean");
            }
        }
        if (while_statement->body) analyze_band(*while_statement->body, true);
    } else if (auto for_statement = dynamic_cast<ForStatement*>(&statement)) {
        if (for_statement->collection) {
            std::string type = analyze_expression(*for_statement->collection);
            if (type != "<unknown>" && type != "Array" &&
                type.rfind("Array<", 0) != 0 &&
                type.rfind("Seq<", 0) != 0 && type != "Seq" &&
                type.rfind("Map<", 0) != 0 &&
                type.rfind("Set<", 0) != 0) {
                add_error(for_statement->span, "B3063",
                          "for collection must be an Array, Map or Set");
            }
        }
        if (for_statement->body) {
            Scope* loop_scope = enter_scope();
            current_ = loop_scope;
            loop_scope->declare(Symbol{
                for_statement->name, SymbolKind::Parameter,
                "<unknown>", {}, for_statement->span, false
            });
            for (auto& nested : for_statement->body->statements) {
                analyze_statement(*nested);
            }
            leave_scope(loop_scope);
        }
    } else if (auto attempt = dynamic_cast<AttemptStatement*>(&statement)) {
        if (attempt->attempt_band) analyze_band(*attempt->attempt_band, true);
        if (attempt->recovery_band) {
            Scope* recovery_scope = enter_scope();
            current_ = recovery_scope;
            recovery_scope->declare(Symbol{
                attempt->recovery_name, SymbolKind::Parameter,
                "Error", {}, attempt->span, false
            });
            for (auto& nested : attempt->recovery_band->statements) {
                analyze_statement(*nested);
            }
            leave_scope(recovery_scope);
        }
        if (attempt->finally_band) analyze_band(*attempt->finally_band, true);
    } else if (auto spawn = dynamic_cast<SpawnStatement*>(&statement)) {
        if (spawn->task) analyze_expression(*spawn->task);
    } else if (auto await = dynamic_cast<AwaitStatement*>(&statement)) {
        if (await->task) analyze_expression(*await->task);
    } else if (auto expression = dynamic_cast<ExpressionStatement*>(&statement)) {
        if (expression->expression) analyze_expression(*expression->expression);
    }
}

std::string SemanticAnalyzer::analyze_expression(Expression& expression) {
    if (auto literal = dynamic_cast<LiteralExpression*>(&expression)) {
        switch (literal->kind) {
            case LiteralExpression::Kind::Integer: return "Integer";
            case LiteralExpression::Kind::Decimal: return "Decimal";
            case LiteralExpression::Kind::String: return "String";
            case LiteralExpression::Kind::Character: return "Character";
            case LiteralExpression::Kind::Boolean: return "Boolean";
            case LiteralExpression::Kind::None: return "None";
        }
    }
    if (auto name = dynamic_cast<NameExpression*>(&expression)) {
        Symbol* symbol = current_->resolve(name->name);
        if (!symbol) {
            add_error(name->span, "B3070",
                      "undefined identifier '" + name->name + "'");
            return "<unknown>";
        }
        return symbol->type_name;
    }
    if (auto array = dynamic_cast<ArrayExpression*>(&expression)) {
        std::string element_type;
        for (auto& element : array->elements) {
            std::string type = analyze_expression(*element);
            if (element_type.empty()) element_type = type;
            else if (element_type != "<unknown>" && type != "<unknown>" &&
                     element_type != type) {
                add_error(array->span, "B3071",
                          "array elements have incompatible types");
            }
        }
        return element_type.empty() ? "Array" : "Array<" + element_type + ">";
    }
    if (auto unary = dynamic_cast<UnaryExpression*>(&expression)) {
        std::string operand = analyze_expression(*unary->operand);
        if (unary->op == "!") {
            if (operand != "<unknown>" && operand != "Boolean") {
                add_error(unary->span, "B3072",
                          "logical negation requires Boolean");
            }
            return "Boolean";
        }
        if (unary->op == "-") {
            if (operand != "<unknown>" && !is_arithmetic(operand)) {
                add_error(unary->span, "B3073",
                          "numeric negation requires Integer or Decimal");
            }
            return operand;
        }
        return unary->op == "&" ? "Borrow<" + operand + ">" : operand;
    }
    if (auto binary = dynamic_cast<BinaryExpression*>(&expression)) {
        std::string left = analyze_expression(*binary->left);
        std::string right = analyze_expression(*binary->right);
        if (binary->op == "&&" || binary->op == "||") {
            if (left != "<unknown>" && left != "Boolean") {
                add_error(binary->span, "B3074",
                          "logical operands must be Boolean");
            }
            if (right != "<unknown>" && right != "Boolean") {
                add_error(binary->span, "B3074",
                          "logical operands must be Boolean");
            }
            return "Boolean";
        }
        if (binary->op == "==" || binary->op == "!=") {
            if (left != "<unknown>" && right != "<unknown>" && left != right) {
                add_error(binary->span, "B3075",
                          "comparison operands have incompatible types");
            }
            return "Boolean";
        }
        if (binary->op == "<" || binary->op == "<=" ||
            binary->op == ">" || binary->op == ">=") {
            if (left != "<unknown>" && right != "<unknown>" && left != right) {
                add_error(binary->span, "B3076",
                          "ordered comparison operands must have the same type");
            }
            return "Boolean";
        }
        if (binary->op == "~>") return right;
        if (left != "<unknown>" && right != "<unknown>" && left != right) {
            add_error(binary->span, "B3077",
                      "arithmetic operands must have the same type");
        }
        if (left != "<unknown>" &&
            left != "Integer" && left != "Decimal" &&
            !(binary->op == "+" && left == "String")) {
            add_error(binary->span, "B3078",
                      "operator '" + binary->op +
                      "' has an incompatible operand type");
        }
        return left;
    }
    if (auto call = dynamic_cast<CallExpression*>(&expression)) {
        std::string callee_type = "<unknown>";
        bool present_call = false;
        if (auto name = dynamic_cast<NameExpression*>(call->callee.get())) {
            present_call = name->name == "present";
            Symbol* symbol = current_->resolve(name->name);
            const RecordDeclaration* record_constructor = nullptr;
            if (symbol && symbol->kind == SymbolKind::Record) {
                for (const auto& declaration : module_.declarations) {
                    const auto* record =
                        dynamic_cast<const RecordDeclaration*>(declaration.get());
                    if (record && record->name == name->name) {
                        record_constructor = record;
                        break;
                    }
                }
                if (record_constructor) {
                    if (call->arguments.size() != record_constructor->fields.size()) {
                        add_error(call->span, "B3081",
                                  "record constructor '" + name->name +
                                  "' has the wrong number of fields");
                    }
                    const std::size_t count = std::min(
                        call->arguments.size(), record_constructor->fields.size());
                    for (std::size_t i = 0; i < call->arguments.size(); ++i) {
                        const std::string argument_type =
                            analyze_expression(*call->arguments[i]);
                        if (i < count && record_constructor->fields[i].type) {
                            const std::string expected =
                                type_name(*record_constructor->fields[i].type);
                            if (argument_type != "<unknown>" &&
                                argument_type != expected) {
                                add_error(call->arguments[i]->span, "B3084",
                                          "record field '" +
                                          record_constructor->fields[i].name +
                                          "' requires " + expected + ", got " +
                                          argument_type);
                            }
                        }
                    }
                    return record_constructor->name;
                }
            }
            if (!symbol && runtime_native_id(name->name)) {
                const auto id = *runtime_native_id(name->name);
                const auto [minimum, maximum] = runtime_native_arity(id);
                if (call->arguments.size() < minimum ||
                    call->arguments.size() > maximum) {
                    add_error(call->span, "B3085",
                              "native function '" + name->name +
                              "' has the wrong number of arguments");
                }
                std::vector<std::string> argument_types;
                argument_types.reserve(call->arguments.size());
                for (auto& argument : call->arguments) {
                    argument_types.push_back(analyze_expression(*argument));
                }
                if (!argument_types.empty()) {
                    const std::string& collection = argument_types[0];
                    const std::size_t open = collection.find('<');
                    const std::string collection_name =
                        collection.substr(0, open);
                    const auto arguments = open == std::string::npos
                        ? std::vector<std::string>{}
                        : generic_arguments(collection, open);
                    if ((name->name == "array_remove" ||
                         name->name == "array_copy") &&
                        collection_name == "Array" &&
                        !arguments.empty()) {
                        return name->name == "array_copy"
                            ? collection
                            : arguments[0];
                    }
                    if ((name->name == "map_get" ||
                         name->name == "map_keys" ||
                         name->name == "map_copy") &&
                        collection_name == "Map" &&
                        arguments.size() == 2) {
                        if (name->name == "map_get") return arguments[1];
                        if (name->name == "map_keys") {
                            return "Array<" + arguments[0] + ">";
                        }
                        return collection;
                    }
                    if ((name->name == "set_items" ||
                         name->name == "set_copy") &&
                        collection_name == "Set" &&
                        arguments.size() == 1) {
                        return name->name == "set_items"
                            ? "Array<" + arguments[0] + ">"
                            : collection;
                    }
                }
                return native_result_type(name->name);
            }
            if (!symbol) {
                add_error(name->span, "B3079",
                          "call to undefined identifier '" + name->name + "'");
            } else if (symbol->kind != SymbolKind::Deed) {
                add_error(call->span, "B3080",
                          "'" + name->name + "' is not callable");
            } else if (!present_call &&
                       call->arguments.size() != symbol->parameter_types.size()) {
                add_error(call->span, "B3081",
                          "call to '" + name->name + "' has " +
                          std::to_string(call->arguments.size()) +
                          " arguments but expects " +
                          std::to_string(symbol->parameter_types.size()));
            }
            callee_type = symbol ? symbol->type_name : "<unknown>";
        } else {
            callee_type = analyze_expression(*call->callee);
        }
        if (present_call) {
            if (call->arguments.size() != 1) {
                add_error(call->span, "B3082",
                          "present expects exactly one value");
            }
            if (!call->arguments.empty()) {
                std::string argument = analyze_expression(*call->arguments[0]);
                return "Maybe<" + argument + ">";
            }
            return "Maybe";
        }
        for (auto& argument : call->arguments) {
            analyze_expression(*argument);
        }
        return callee_type;
    }
    if (auto member = dynamic_cast<MemberExpression*>(&expression)) {
        std::string object_type = analyze_expression(*member->object);
        const Symbol* record = root_.resolve(object_type);
        if (record && record->kind == SymbolKind::Record) {
            for (const auto& declaration : module_.declarations) {
                if (auto record_decl =
                        dynamic_cast<const RecordDeclaration*>(declaration.get())) {
                    if (record_decl->name == object_type) {
                        for (const auto& field : record_decl->fields) {
                            if (field.name == member->member) {
                                return field.type
                                    ? type_name(*field.type) : "<unknown>";
                            }
                        }
                        add_error(member->span, "B3083",
                                  "record '" + object_type +
                                  "' has no field '" + member->member + "'");
                        return "<unknown>";
                    }
                }
            }
        }
        return "<unknown>";
    }
    if (auto index = dynamic_cast<IndexExpression*>(&expression)) {
        std::string object_type = analyze_expression(*index->object);
        std::string index_type = analyze_expression(*index->index);
        if (object_type.rfind("Array<", 0) == 0 &&
            object_type.size() > 6) {
            if (index_type != "<unknown>" && index_type != "Integer") {
                add_error(index->span, "B3084",
                          "array index must be Integer");
            }
            return object_type.substr(6, object_type.size() - 7);
        }
        if (object_type.rfind("Map<", 0) == 0) {
            const auto arguments = generic_arguments(
                object_type, object_type.find('<'));
            if (arguments.size() == 2) {
                if (index_type != "<unknown>" &&
                    !semantic_type_compatible(arguments[0], index_type)) {
                    add_error(index->span, "B3086",
                              "map index requires " + arguments[0] +
                              ", got " + index_type);
                }
                return arguments[1];
            }
        }
        return "<unknown>";
    }
    return "<unknown>";
}

} // namespace bhasa
