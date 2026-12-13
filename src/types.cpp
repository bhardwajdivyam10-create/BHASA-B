#include "bhasa/types.hpp"
#include "bhasa/runtime.hpp"

#include <algorithm>
#include <utility>

namespace bhasa {

namespace {

bool primitive_name(const std::string& name) {
    return name == "Integer" || name == "Decimal" ||
           name == "Boolean" || name == "Character" ||
           name == "String" || name == "Void";
}

bool hashable_type(const BType& type) {
    return type.kind == TypeKind::Unknown ||
           type.kind == TypeKind::Integer ||
           type.kind == TypeKind::Decimal ||
           type.kind == TypeKind::Boolean ||
           type.kind == TypeKind::Character ||
           type.kind == TypeKind::String;
}

} // namespace

BType BType::primitive(const std::string& name) {
    if (name == "Integer") return {TypeKind::Integer, name, {}};
    if (name == "Decimal") return {TypeKind::Decimal, name, {}};
    if (name == "Boolean") return {TypeKind::Boolean, name, {}};
    if (name == "Character") return {TypeKind::Character, name, {}};
    if (name == "String") return {TypeKind::String, name, {}};
    if (name == "Void") return {TypeKind::Void, name, {}};
    return {TypeKind::Unknown, name, {}};
}

BType BType::array(const BType& element) {
    return {TypeKind::Array, "Array", {element}};
}

BType BType::optional(const BType& element) {
    return {TypeKind::Optional, "Maybe", {element}};
}

BType BType::record(const std::string& name) {
    return {TypeKind::Record, name, {}};
}

BType BType::kind_type(const std::string& name) {
    return {TypeKind::Kind, name, {}};
}

BType BType::function(std::vector<BType> parameters, BType result) {
    BType function{TypeKind::Function, "Function", {}};
    function.arguments.reserve(parameters.size() + 1);
    for (BType& parameter : parameters) {
        function.arguments.push_back(std::move(parameter));
    }
    function.arguments.push_back(std::move(result));
    return function;
}

std::string BType::display() const {
    if (kind == TypeKind::Unknown) return name.empty() ? "Unknown" : name;
    if (kind == TypeKind::None) return "None";
    if (kind == TypeKind::Array && !arguments.empty()) {
        return "Array<" + arguments[0].display() + ">";
    }
    if (kind == TypeKind::Optional && !arguments.empty()) {
        return "Maybe<" + arguments[0].display() + ">";
    }
    if (kind == TypeKind::Function && !arguments.empty()) {
        std::string result = arguments.back().display();
        std::string text = "Function(";
        for (std::size_t i = 0; i + 1 < arguments.size(); ++i) {
            if (i != 0) text += ",";
            text += arguments[i].display();
        }
        return text + ")->" + result;
    }
    if (kind == TypeKind::Kind) {
        if ((name == "Map" || name == "Set") && !arguments.empty()) {
            std::string text = name + "<";
            for (std::size_t i = 0; i < arguments.size(); ++i) {
                if (i != 0) text += ",";
                text += arguments[i].display();
            }
            return text + ">";
        }
        return "Kind<" + name + ">";
    }
    if (!name.empty()) return name;
    return "Unknown";
}

bool TypeCompatibility::invariant(const BType& left, const BType& right) {
    if (left.kind != right.kind) return false;
    if (left.name != right.name && left.kind != TypeKind::Array &&
        left.kind != TypeKind::Optional && left.kind != TypeKind::Function) {
        return false;
    }
    if (left.arguments.size() != right.arguments.size()) return false;
    for (std::size_t i = 0; i < left.arguments.size(); ++i) {
        if (!compatible(left.arguments[i], right.arguments[i])) return false;
    }
    return true;
}

bool TypeCompatibility::compatible(const BType& expected, const BType& actual) {
    if (expected.kind == TypeKind::Unknown ||
        actual.kind == TypeKind::Unknown) return true;
    if (expected.kind == TypeKind::Optional) {
        if (actual.kind == TypeKind::None) return true;
        if (actual.kind == TypeKind::Optional) {
            return compatible(expected.arguments[0], actual.arguments[0]);
        }
        return compatible(expected.arguments[0], actual);
    }
    if (actual.kind == TypeKind::Optional) {
        if (expected.kind == TypeKind::None) return true;
        return compatible(expected, actual.arguments[0]);
    }
    if (expected.kind == TypeKind::Array || actual.kind == TypeKind::Array) {
        if (expected.kind != actual.kind) return false;
        if (expected.arguments.size() != 1 ||
            actual.arguments.size() != 1) return false;
        return compatible(expected.arguments[0], actual.arguments[0]);
    }
    if (expected.kind == TypeKind::Function ||
        actual.kind == TypeKind::Function) {
        if (expected.kind != actual.kind) return false;
        return invariant(expected, actual);
    }
    if (expected.kind == TypeKind::Kind ||
        actual.kind == TypeKind::Kind) {
        if (expected.kind != actual.kind || expected.name != actual.name) {
            return false;
        }
        if (expected.arguments.size() != actual.arguments.size()) {
            return expected.arguments.empty() || actual.arguments.empty();
        }
        for (std::size_t i = 0; i < expected.arguments.size(); ++i) {
            if (!compatible(expected.arguments[i], actual.arguments[i])) {
                return false;
            }
        }
        return true;
    }
    if (expected.kind == TypeKind::Record ||
        actual.kind == TypeKind::Record) {
        return expected.kind == actual.kind &&
               expected.name == actual.name;
    }
    return expected.kind == actual.kind &&
           expected.name == actual.name;
}

TypeEnvironment::TypeEnvironment(TypeEnvironment* parent) : parent_(parent) {}

bool TypeEnvironment::define(const std::string& name, const TypeBinding& binding) {
    if (bindings_.find(name) != bindings_.end()) return false;
    bindings_.emplace(name, binding);
    return true;
}

const TypeBinding* TypeEnvironment::lookup(const std::string& name) const {
    for (const TypeEnvironment* scope = this; scope;
         scope = scope->parent_) {
        auto found = scope->bindings_.find(name);
        if (found != scope->bindings_.end()) return &found->second;
    }
    return nullptr;
}

bool TypeEnvironment::user_type_exists(const std::string& name) const {
    for (const TypeEnvironment* scope = this; scope;
         scope = scope->parent_) {
        if (scope->user_types_.find(name) != scope->user_types_.end()) return true;
    }
    return false;
}

bool TypeEnvironment::define_user_type(const std::string& name, const BType& type) {
    if (user_types_.find(name) != user_types_.end()) return false;
    user_types_.emplace(name, type);
    return true;
}

TypeChecker::TypeChecker(SourceText source, const ModuleDocument& module)
    : source_(std::move(source)), module_(module),
      root_(nullptr), environment_(&root_) {}

bool TypeChecker::check() {
    initialize_types();
    check_declarations();
    return diagnostics_.empty();
}

const std::vector<Diagnostic>& TypeChecker::diagnostics() const {
    return diagnostics_;
}

void TypeChecker::error(const SourceSpan& span, const std::string& code,
                       const std::string& message) {
    diagnostics_.push_back({
        Severity::Error, "types", code, message, source_.path,
        span.line, span.column, span.length == 0 ? 1 : span.length
    });
}

void TypeChecker::initialize_types() {
    root_.define("Integer", {BType::primitive("Integer"), true, {}});
    root_.define("Decimal", {BType::primitive("Decimal"), true, {}});
    root_.define("Boolean", {BType::primitive("Boolean"), true, {}});
    root_.define("Character", {BType::primitive("Character"), true, {}});
    root_.define("String", {BType::primitive("String"), true, {}});
    root_.define("Void", {BType::primitive("Void"), true, {}});

    for (const auto& declaration : module_.declarations) {
        if (auto record = dynamic_cast<const RecordDeclaration*>(declaration.get())) {
            root_.define_user_type(record->name, BType::record(record->name));
            root_.define(record->name, {
                BType::record(record->name), true, record->span
            });
        } else if (auto kind = dynamic_cast<const KindDeclaration*>(declaration.get())) {
            root_.define_user_type(kind->name, BType::kind_type(kind->name));
            root_.define(kind->name, {
                BType::kind_type(kind->name), true, kind->span
            });
        } else if (auto bind = dynamic_cast<const BindDeclaration*>(declaration.get())) {
            BType type = bind->type
                ? resolve_ast_type(*bind->type)
                : (bind->value ? expression_type(*bind->value)
                               : BType::primitive("Void"));
            root_.define(bind->name, {type, !bind->fixed, bind->span});
        } else if (auto deed = dynamic_cast<const DeedDeclaration*>(declaration.get())) {
            std::vector<BType> parameters;
            for (const auto& parameter : deed->parameters) {
                parameters.push_back(parameter.type
                    ? resolve_ast_type(*parameter.type)
                    : BType(TypeKind::Unknown, "Unknown", {}));
            }
            BType result = deed->return_type
                ? resolve_ast_type(*deed->return_type)
                : BType::primitive("Void");
            root_.define(deed->name, {
                BType::function(parameters, result), false, deed->span
            });
        }
    }
}

BType TypeChecker::resolve_ast_type(const TypeNode& node) {
        if (node.optional) {
            if (node.name == "Maybe" && !node.arguments.empty()) {
                return BType::optional(resolve_ast_type(*node.arguments[0]));
            }
            BType base;
            if (node.name == "Integer" || node.name == "Decimal" ||
                node.name == "Boolean" || node.name == "Character" ||
                node.name == "String" || node.name == "Void") {
                base = BType::primitive(node.name);
            } else if (node.name == "Array" || node.name == "Seq") {
                base = node.arguments.empty()
                    ? BType::array(BType(TypeKind::Unknown, "Unknown", {}))
                    : BType::array(resolve_ast_type(*node.arguments[0]));
            } else if (node.name == "Map" || node.name == "Set") {
                base = BType::kind_type(node.name);
                for (const auto& argument : node.arguments) {
                    base.arguments.push_back(resolve_ast_type(*argument));
                }
                const std::size_t expected_count =
                    node.name == "Map" ? 2 : 1;
                if (base.arguments.size() != expected_count) {
                    error(node.span, "B4003",
                          node.name + " requires " +
                          std::to_string(expected_count) +
                          " type argument(s)");
                } else if (!hashable_type(base.arguments[0])) {
                    error(node.arguments[0]->span, "B4042",
                          node.name +
                          (node.name == "Map" ? " keys" : " items") +
                          " must use a hashable scalar type");
                }
            } else if (root_.user_type_exists(node.name)) {
                base = root_.lookup(node.name)->type;
            } else {
                error(node.span, "B4002", "undefined type '" + node.name + "'");
                base = BType(TypeKind::Unknown, node.name, {});
            }
            return BType::optional(base);
        }

        if (node.name == "Maybe") {
            if (node.arguments.empty()) {
                error(node.span, "B4001", "Maybe requires an element type");
                return BType(TypeKind::Unknown, "Unknown", {});
            }
            return BType::optional(resolve_ast_type(*node.arguments[0]));
        }
        if (node.name == "Array" || node.name == "Seq") {
            if (node.arguments.empty()) {
                return BType::array(BType(TypeKind::Unknown, "Unknown", {}));
            }
            return BType::array(resolve_ast_type(*node.arguments[0]));
        }
        if (node.name == "Map" || node.name == "Set") {
            const std::size_t expected_count = node.name == "Map" ? 2 : 1;
            if (node.arguments.size() != expected_count) {
                error(node.span, "B4003",
                      node.name + " requires " +
                      std::to_string(expected_count) + " type argument(s)");
                return BType::kind_type(node.name);
            }
            BType collection = BType::kind_type(node.name);
            for (const auto& argument : node.arguments) {
                collection.arguments.push_back(resolve_ast_type(*argument));
            }
            const BType& hashed_type = collection.arguments.front();
            if (!hashable_type(hashed_type)) {
                error(node.arguments[0]->span, "B4042",
                      node.name +
                      (node.name == "Map" ? " keys" : " items") +
                      " must use a hashable scalar type");
            }
            return collection;
        }
        if (node.name == "Integer" || node.name == "Decimal" ||
            node.name == "Boolean" || node.name == "Character" ||
            node.name == "String" || node.name == "Void") {
            return BType::primitive(node.name);
        }
        if (node.name == "relay" || node.name == "channel") {
            BType base{TypeKind::Kind, node.name, {}};
            if (!node.arguments.empty()) base.arguments.push_back(
                resolve_ast_type(*node.arguments[0]));
            return base;
        }
        if (root_.user_type_exists(node.name)) {
            BType base = root_.lookup(node.name)
                ? root_.lookup(node.name)->type
                : BType::record(node.name);
            if (base.kind == TypeKind::Kind) {
                for (const auto& argument : node.arguments) {
                    base.arguments.push_back(resolve_ast_type(*argument));
                }
            }
            return base;
        }
        if (node.name != "<invalid>") {
            error(node.span, "B4002", "undefined type '" + node.name + "'");
            return BType(TypeKind::Unknown, node.name, {});
        }
        return BType(TypeKind::Unknown, "Unknown", {});
    }

    bool TypeChecker::ast_type_is_declared(const TypeNode& node) {
        if (primitive_name(node.name) || node.name == "Maybe" ||
            node.name == "Array" || node.name == "Seq" ||
            node.name == "Map" || node.name == "Set" ||
            node.name == "relay" || node.name == "channel") {
            return true;
        }
        return root_.user_type_exists(node.name);
    }

    BType TypeChecker::resolve_record_member(const BType& record,
                                             const std::string& member,
                                             const SourceSpan& span) {
        if (record.kind != TypeKind::Record) return BType(TypeKind::Unknown, "Unknown", {});
        for (const auto& declaration : module_.declarations) {
            if (auto record_decl =
                    dynamic_cast<const RecordDeclaration*>(declaration.get())) {
                if (record_decl->name != record.name) continue;
                for (const auto& field : record_decl->fields) {
                    if (field.name == member) {
                        return field.type
                            ? resolve_ast_type(*field.type)
                            : BType(TypeKind::Unknown, "Unknown", {});
                    }
                }
                error(span, "B4010",
                      "record '" + record.name + "' has no field '" + member + "'");
                return BType(TypeKind::Unknown, "Unknown", {});
            }
        }
        return BType(TypeKind::Unknown, "Unknown", {});
    }

    void TypeChecker::check_declarations() {
        for (const auto& declaration : module_.declarations) {
            check_declaration(*declaration);
        }
    }

    void TypeChecker::check_declaration(const AstNode& declaration) {
        if (auto record = dynamic_cast<const RecordDeclaration*>(&declaration)) {
            for (const auto& field : record->fields) {
                if (field.type) {
                    if (!ast_type_is_declared(*field.type)) {
                        error(field.span, "B4002",
                              "undefined record field type '" + field.type->name + "'");
                    } else {
                        resolve_ast_type(*field.type);
                    }
                }
            }
        } else if (auto kind = dynamic_cast<const KindDeclaration*>(&declaration)) {
            if (kind->parameters.empty()) {
                error(kind->span, "B4003",
                      "kind '" + kind->name + "' declares no generic parameters");
            }
        } else if (auto bind = dynamic_cast<const BindDeclaration*>(&declaration)) {
            BType declared = bind->type
                ? resolve_ast_type(*bind->type)
                : BType(TypeKind::Unknown, "Unknown", {});
            if (bind->value) {
                BType actual = expression_type(*bind->value);
                if (bind->type &&
                    !TypeCompatibility::compatible(declared, actual)) {
                    error(bind->span, "B4004",
                          "cannot assign " + actual.display() +
                          " to binding of type " + declared.display());
                }
            } else {
                error(bind->span, "B4005", "binding has no initializer");
            }
        } else if (auto deed = dynamic_cast<const DeedDeclaration*>(&declaration)) {
            TypeEnvironment deed_environment(environment_);
            environment_ = &deed_environment;
            inside_deed_ = true;
            current_result_ = deed->return_type
                ? resolve_ast_type(*deed->return_type)
                : BType::primitive("Void");

            for (const auto& parameter : deed->parameters) {
                if (!parameter.type) {
                    error(parameter.span, "B4006",
                          "deed parameter '" + parameter.name + "' has no type");
                    continue;
                }
                if (!ast_type_is_declared(*parameter.type)) {
                    error(parameter.span, "B4002",
                          "undefined parameter type '" + parameter.type->name + "'");
                }
                BType type = resolve_ast_type(*parameter.type);
                deed_environment.define(parameter.name, {
                    type, false, parameter.span
                });
            }
            if (deed->body) check_band(*deed->body);
            inside_deed_ = false;
            environment_ = &root_;
        } else if (auto entry = dynamic_cast<const EntryDeclaration*>(&declaration)) {
            TypeEnvironment entry_environment(environment_);
            environment_ = &entry_environment;
            inside_deed_ = false;
            if (entry->body) check_band(*entry->body);
            environment_ = &root_;
        }
    }

    void TypeChecker::check_band(Band& band) {
        TypeEnvironment band_environment(environment_);
        TypeEnvironment* previous = environment_;
        environment_ = &band_environment;
        for (auto& statement : band.statements) {
            check_statement(*statement);
        }
        environment_ = previous;
    }

    void TypeChecker::check_statement(Statement& statement) {
        if (auto bind = dynamic_cast<BindStatement*>(&statement)) {
            BType declared = bind->type
                ? resolve_ast_type(*bind->type)
                : BType(TypeKind::Unknown, "Unknown", {});
            BType actual = bind->value
                ? expression_type(*bind->value)
                : BType(TypeKind::Unknown, "Unknown", {});
            if (bind->type &&
                !TypeCompatibility::compatible(declared, actual)) {
                error(bind->span, "B4007",
                      "cannot assign " + actual.display() +
                      " to binding of type " + declared.display());
            }
            if (!bind->name.empty()) {
                if (!environment_->define(bind->name, {
                        declared.kind == TypeKind::Unknown ? actual : declared,
                        bind->fixed, bind->span})) {
                    error(bind->span, "B4008",
                          "duplicate binding '" + bind->name + "'");
                }
            }
        } else if (auto yield = dynamic_cast<YieldStatement*>(&statement)) {
            if (!inside_deed_) {
                error(yield->span, "B4009",
                      "yield is only valid inside a deed");
            }
            if (yield->value) {
                BType actual = expression_type(*yield->value);
                if (inside_deed_ &&
                    !TypeCompatibility::compatible(current_result_, actual)) {
                    error(yield->span, "B4011",
                          "yield type " + actual.display() +
                          " does not match deed result " + current_result_.display());
                }
            }
        } else if (auto ret = dynamic_cast<ReturnStatement*>(&statement)) {
            if (!inside_deed_) {
                error(ret->span, "B4012",
                      "return is only valid inside a deed");
            }
            if (ret->value) expression_type(*ret->value);
        } else if (auto show = dynamic_cast<ShowStatement*>(&statement)) {
            if (show->value) expression_type(*show->value);
        } else if (auto throw_statement =
                       dynamic_cast<ThrowStatement*>(&statement)) {
            if (throw_statement->value) expression_type(*throw_statement->value);
        } else if (auto when = dynamic_cast<WhenStatement*>(&statement)) {
            if (when->condition) {
                BType type = expression_type(*when->condition);
                if (type.kind != TypeKind::Unknown &&
                    type.kind != TypeKind::Boolean) {
                    error(when->span, "B4013",
                          "when condition must be Boolean, got " +
                          type.display());
                }
            }
            if (when->then_band) check_band(*when->then_band);
            if (when->otherwise_band) check_band(*when->otherwise_band);
        } else if (auto repeat = dynamic_cast<RepeatStatement*>(&statement)) {
            if (repeat->count) {
                BType type = expression_type(*repeat->count);
                if (type.kind != TypeKind::Unknown &&
                    type.kind != TypeKind::Integer) {
                    error(repeat->span, "B4014",
                          "repeat count must be Integer, got " +
                          type.display());
                }
            }
            if (repeat->body) check_band(*repeat->body);
        } else if (auto while_statement =
                       dynamic_cast<WhileStatement*>(&statement)) {
            if (while_statement->condition) {
                BType type = expression_type(*while_statement->condition);
                if (type.kind != TypeKind::Unknown &&
                    type.kind != TypeKind::Boolean) {
                    error(while_statement->span, "B4015",
                          "while condition must be Boolean, got " +
                          type.display());
                }
            }
            if (while_statement->body) check_band(*while_statement->body);
        } else if (auto for_statement = dynamic_cast<ForStatement*>(&statement)) {
            BType collection = for_statement->collection
                ? expression_type(*for_statement->collection)
                : BType(TypeKind::Unknown, "Unknown", {});
            if (collection.kind != TypeKind::Unknown &&
                collection.kind != TypeKind::Array &&
                !(collection.kind == TypeKind::Kind &&
                  (collection.name == "Map" || collection.name == "Set"))) {
                error(for_statement->span, "B4016",
                      "for collection must be Array, Map or Set, got " +
                      collection.display());
            }
            if (for_statement->body) {
                TypeEnvironment* previous = environment_;
                TypeEnvironment loop_environment(environment_);
                environment_ = &loop_environment;
                BType item(TypeKind::Unknown, "Unknown", {});
                if (!collection.arguments.empty() &&
                    (collection.kind == TypeKind::Array ||
                     (collection.kind == TypeKind::Kind &&
                      (collection.name == "Map" ||
                       collection.name == "Set")))) {
                    item = collection.arguments[0];
                }
                loop_environment.define(for_statement->name, {
                    item, false, for_statement->span
                });
                for (auto& nested : for_statement->body->statements) {
                    check_statement(*nested);
                }
                environment_ = previous;
            }
        } else if (auto attempt = dynamic_cast<AttemptStatement*>(&statement)) {
            if (attempt->attempt_band) check_band(*attempt->attempt_band);
            if (attempt->recovery_band) check_band(*attempt->recovery_band);
            if (attempt->finally_band) check_band(*attempt->finally_band);
        } else if (auto spawn = dynamic_cast<SpawnStatement*>(&statement)) {
            if (spawn->task) expression_type(*spawn->task);
        } else if (auto await = dynamic_cast<AwaitStatement*>(&statement)) {
            if (await->task) expression_type(*await->task);
        } else if (auto expression =
                       dynamic_cast<ExpressionStatement*>(&statement)) {
            if (expression->expression) expression_type(*expression->expression);
        }
    }

BType TypeChecker::expression_type(Expression& expression) {
        if (auto literal = dynamic_cast<LiteralExpression*>(&expression)) {
            switch (literal->kind) {
                case LiteralExpression::Kind::Integer:
                    return BType::primitive("Integer");
                case LiteralExpression::Kind::Decimal:
                    return BType::primitive("Decimal");
                case LiteralExpression::Kind::Boolean:
                    return BType::primitive("Boolean");
                case LiteralExpression::Kind::Character:
                    return BType::primitive("Character");
                case LiteralExpression::Kind::String:
                    return BType::primitive("String");
                case LiteralExpression::Kind::None:
                    return BType{TypeKind::None, "None", {}};
            }
        }
        if (auto name = dynamic_cast<NameExpression*>(&expression)) {
            const TypeBinding* binding = environment_->lookup(name->name);
            if (!binding) {
                error(name->span, "B4017",
                      "undefined identifier '" + name->name + "'");
                return BType(TypeKind::Unknown, "Unknown", {});
            }
            return binding->type;
        }
        if (auto array = dynamic_cast<ArrayExpression*>(&expression)) {
            BType element(TypeKind::Unknown, "Unknown", {});
            for (auto& item : array->elements) {
                BType item_type = expression_type(*item);
                if (element.kind == TypeKind::Unknown) {
                    element = item_type;
                } else if (!TypeCompatibility::compatible(element, item_type)) {
                    error(array->span, "B4018",
                          "array element type " + item_type.display() +
                          " conflicts with " + element.display());
                }
            }
            if (array->elements.empty()) {
                return BType::array(BType(TypeKind::Unknown, "Unknown", {}));
            }
            return BType::array(element);
        }
        if (auto unary = dynamic_cast<UnaryExpression*>(&expression)) {
            BType operand = expression_type(*unary->operand);
            if (unary->op == "-") {
                if (operand.kind != TypeKind::Unknown &&
                    operand.kind != TypeKind::Integer &&
                    operand.kind != TypeKind::Decimal) {
                    error(unary->span, "B4019",
                          "numeric negation requires Integer or Decimal");
                }
                return operand;
            }
            if (unary->op == "!") {
                if (operand.kind != TypeKind::Unknown &&
                    operand.kind != TypeKind::Boolean) {
                    error(unary->span, "B4020",
                          "logical negation requires Boolean");
                }
                return BType::primitive("Boolean");
            }
            if (unary->op == "&") {
                return BType(TypeKind::Kind, "Borrow", {operand});
            }
        }
        if (auto binary = dynamic_cast<BinaryExpression*>(&expression)) {
            BType left = expression_type(*binary->left);
            BType right = expression_type(*binary->right);

            if (binary->op == "&&" || binary->op == "||") {
                if (left.kind != TypeKind::Unknown &&
                    left.kind != TypeKind::Boolean) {
                    error(binary->span, "B4021",
                          "logical left operand must be Boolean");
                }
                if (right.kind != TypeKind::Unknown &&
                    right.kind != TypeKind::Boolean) {
                    error(binary->span, "B4021",
                          "logical right operand must be Boolean");
                }
                return BType::primitive("Boolean");
            }
            if (binary->op == "==" || binary->op == "!=") {
                if (!TypeCompatibility::compatible(left, right)) {
                    error(binary->span, "B4022",
                          "cannot compare " + left.display() +
                          " with " + right.display());
                }
                return BType::primitive("Boolean");
            }
            if (binary->op == "<" || binary->op == "<=" ||
                binary->op == ">" || binary->op == ">=") {
                if (!TypeCompatibility::compatible(left, right)) {
                    error(binary->span, "B4023",
                          "cannot compare " + left.display() +
                          " with " + right.display());
                }
                return BType::primitive("Boolean");
            }
            if (binary->op == "~>") return right;
            if (!TypeCompatibility::compatible(left, right)) {
                error(binary->span, "B4024",
                      "operator '" + binary->op +
                      "' cannot combine " + left.display() +
                      " and " + right.display());
                return BType(TypeKind::Unknown, "Unknown", {});
            }
            if (left.kind != TypeKind::Integer &&
                left.kind != TypeKind::Decimal &&
                !(binary->op == "+" && left.kind == TypeKind::String) &&
                left.kind != TypeKind::Unknown) {
                error(binary->span, "B4025",
                      "operator '" + binary->op +
                      "' is invalid for " + left.display());
                return BType(TypeKind::Unknown, "Unknown", {});
            }
            return left;
        }
        if (auto call = dynamic_cast<CallExpression*>(&expression)) {
            if (auto name = dynamic_cast<NameExpression*>(call->callee.get())) {
                if (name->name == "present") {
                    if (call->arguments.size() != 1) {
                        error(call->span, "B4026",
                              "present expects exactly one argument");
                        return BType(TypeKind::Unknown, "Unknown", {});
                    }
                    BType argument = expression_type(*call->arguments[0]);
                    return BType::optional(argument);
                }
                for (const auto& declaration : module_.declarations) {
                    const auto* record =
                        dynamic_cast<const RecordDeclaration*>(declaration.get());
                    if (!record || record->name != name->name) continue;
                    if (call->arguments.size() != record->fields.size()) {
                        error(call->span, "B4033",
                              "record constructor '" + record->name +
                              "' expects " +
                              std::to_string(record->fields.size()) +
                              " field value(s)");
                    }
                    const std::size_t count = std::min(
                        call->arguments.size(), record->fields.size());
                    for (std::size_t i = 0; i < call->arguments.size(); ++i) {
                        BType actual = expression_type(*call->arguments[i]);
                        if (i < count && record->fields[i].type) {
                            BType expected =
                                resolve_ast_type(*record->fields[i].type);
                            if (!TypeCompatibility::compatible(expected, actual)) {
                                error(call->arguments[i]->span, "B4034",
                                      "record field '" +
                                      record->fields[i].name + "' requires " +
                                      expected.display() + ", got " +
                                      actual.display());
                            }
                        }
                    }
                    return BType::record(record->name);
                }
                const TypeBinding* binding = environment_->lookup(name->name);
                if (!binding) {
                    const auto native_id = runtime_native_id(name->name);
                    if (native_id) {
                        const auto [minimum, maximum] =
                            runtime_native_arity(*native_id);
                        std::vector<BType> arguments;
                        arguments.reserve(call->arguments.size());
                        for (auto& argument : call->arguments) {
                            arguments.push_back(expression_type(*argument));
                        }
                        if (arguments.size() < minimum ||
                            arguments.size() > maximum) {
                            error(call->span, "B4035",
                                  "native function '" + name->name +
                                  "' has the wrong number of arguments");
                        }
                        auto require_argument =
                            [&](std::size_t index, const BType& expected) {
                                if (index < arguments.size() &&
                                    !TypeCompatibility::compatible(
                                        expected, arguments[index])) {
                                    error(call->arguments[index]->span, "B4036",
                                          "native function '" + name->name +
                                          "' argument " +
                                          std::to_string(index + 1) +
                                          " requires " + expected.display() +
                                          ", got " +
                                          arguments[index].display());
                                }
                            };
                        const BType string_type =
                            BType::primitive("String");
                        const BType integer_type =
                            BType::primitive("Integer");
                        const BType boolean_type =
                            BType::primitive("Boolean");
                        BType result{TypeKind::Unknown, "Unknown", {}};
                        if (name->name == "text_length") {
                            require_argument(0, string_type);
                            result = integer_type;
                        } else if (name->name == "text_find") {
                            require_argument(0, string_type);
                            require_argument(1, string_type);
                            result = integer_type;
                        } else if (name->name == "text_slice") {
                            require_argument(0, string_type);
                            require_argument(1, integer_type);
                            require_argument(2, integer_type);
                            result = string_type;
                        } else if (name->name == "print" ||
                                   name->name == "println") {
                            result = BType::primitive("Void");
                        } else if (name->name == "input") {
                            result = string_type;
                        } else if (name->name == "type_name" ||
                                   name->name == "to_string") {
                            result = string_type;
                        } else if (name->name == "to_integer") {
                            result = integer_type;
                        } else if (name->name == "to_decimal") {
                            result = BType::primitive("Decimal");
                        } else if (name->name == "assert") {
                            require_argument(0, boolean_type);
                            result = BType::primitive("Void");
                        } else if (name->name == "raise_error") {
                            result = BType::primitive("Void");
                        } else if (name->name == "math_abs" ||
                                   name->name == "math_min" ||
                                   name->name == "math_max") {
                            if (name->name == "math_abs") {
                                require_argument(0, arguments.empty()
                                    ? integer_type
                                    : (arguments[0].kind == TypeKind::Decimal
                                        ? BType::primitive("Decimal")
                                        : integer_type));
                                result = arguments.empty()
                                    ? integer_type : arguments[0];
                            } else {
                                if (arguments.size() == 2) {
                                    require_argument(0, arguments[1]);
                                    require_argument(1, arguments[0]);
                                }
                                result = arguments.empty()
                                    ? integer_type : arguments[0];
                            }
                        } else if (name->name == "math_pow") {
                            require_argument(0, BType::primitive("Decimal"));
                            require_argument(1, BType::primitive("Decimal"));
                            result = BType::primitive("Decimal");
                        } else if (name->name == "math_sqrt" ||
                                   name->name == "math_floor" ||
                                   name->name == "math_ceil" ||
                                   name->name == "math_round" ||
                                   name->name == "math_sin" ||
                                   name->name == "math_cos" ||
                                   name->name == "math_tan" ||
                                   name->name == "math_log" ||
                                   name->name == "math_exp" ||
                                   name->name == "math_is_finite" ||
                                   name->name == "math_is_integer") {
                            if (name->name != "math_is_finite" &&
                                name->name != "math_is_integer") {
                                if (name->name == "math_sqrt" &&
                                    !arguments.empty() &&
                                    arguments[0].kind != TypeKind::Integer &&
                                    arguments[0].kind != TypeKind::Decimal &&
                                    arguments[0].kind != TypeKind::Unknown) {
                                    error(call->arguments[0]->span, "B4036",
                                          "math_sqrt requires Integer or Decimal");
                                } else if (name->name != "math_sqrt") {
                                    require_argument(
                                        0, BType::primitive("Decimal"));
                                }
                            }
                            if (name->name == "math_is_finite" ||
                                name->name == "math_is_integer") {
                                result = boolean_type;
                            } else if (name->name == "math_floor" ||
                                       name->name == "math_ceil" ||
                                       name->name == "math_round") {
                                require_argument(0, BType::primitive("Decimal"));
                                result = integer_type;
                            } else {
                                result = BType::primitive("Decimal");
                            }
                        } else if (name->name == "math_pi") {
                            result = BType::primitive("Decimal");
                        } else if (name->name == "text_contains") {
                            require_argument(0, string_type);
                            require_argument(1, string_type);
                            result = boolean_type;
                        } else if (name->name == "text_replace") {
                            require_argument(0, string_type);
                            require_argument(1, string_type);
                            require_argument(2, string_type);
                            result = string_type;
                        } else if (name->name == "text_split") {
                            require_argument(0, string_type);
                            require_argument(1, string_type);
                            result = BType::array(string_type);
                        } else if (name->name == "text_join") {
                            require_argument(1, string_type);
                            result = string_type;
                        } else if (name->name == "text_trim" ||
                                   name->name == "text_upper" ||
                                   name->name == "text_lower") {
                            require_argument(0, string_type);
                            result = string_type;
                        } else if (name->name == "text_compare") {
                            require_argument(0, string_type);
                            require_argument(1, string_type);
                            result = integer_type;
                        } else if (name->name == "array_sort") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Array &&
                                !arguments[0].arguments.empty()) {
                                result = arguments[0];
                            } else {
                                error(call->span, "B4036",
                                      "array_sort expects an Array");
                            }
                        } else if (name->name == "array_find") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Array &&
                                !arguments[0].arguments.empty()) {
                                require_argument(1,
                                                 arguments[0].arguments[0]);
                                result = integer_type;
                            } else {
                                error(call->span, "B4036",
                                      "array_find expects an Array");
                            }
                        } else if (name->name == "collection_copy") {
                            if (!arguments.empty()) result = arguments[0];
                        } else if (name->name == "collection_equals") {
                            result = boolean_type;
                        } else if (name->name == "map_keys_all") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Kind &&
                                arguments[0].name == "Map" &&
                                arguments[0].arguments.size() == 2) {
                                result = BType::array(
                                    arguments[0].arguments[0]);
                            }
                        } else if (name->name == "map_values_all") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Kind &&
                                arguments[0].name == "Map" &&
                                arguments[0].arguments.size() == 2) {
                                result = BType::array(
                                    arguments[0].arguments[1]);
                            }
                        } else if (name->name == "set_items_all") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Kind &&
                                arguments[0].name == "Set" &&
                                !arguments[0].arguments.empty()) {
                                result = BType::array(
                                    arguments[0].arguments[0]);
                            }
                        } else if (name->name == "fs_read" ||
                                   name->name == "fs_base_name" ||
                                   name->name == "fs_dir_name") {
                            require_argument(0, string_type);
                            result = string_type;
                        } else if (name->name == "fs_write" ||
                                   name->name == "fs_append") {
                            require_argument(0, string_type);
                            require_argument(1, string_type);
                            result = BType::primitive("Void");
                        } else if (name->name == "fs_exists") {
                            require_argument(0, string_type);
                            result = boolean_type;
                        } else if (name->name == "fs_list") {
                            require_argument(0, string_type);
                            result = BType::array(string_type);
                        } else if (name->name == "fs_make_dir") {
                            require_argument(0, string_type);
                            result = boolean_type;
                        } else if (name->name == "time_now") {
                            result = integer_type;
                        } else if (name->name == "time_steady" ||
                                   name->name == "time_from_millis") {
                            result = BType::primitive("Decimal");
                        } else if (name->name == "time_format") {
                            require_argument(0, integer_type);
                            require_argument(1, string_type);
                            result = string_type;
                        } else if (name->name == "random_seed") {
                            require_argument(0, integer_type);
                            result = BType::primitive("Void");
                        } else if (name->name == "random_integer") {
                            require_argument(0, integer_type);
                            require_argument(1, integer_type);
                            result = integer_type;
                        } else if (name->name == "random_decimal") {
                            result = BType::primitive("Decimal");
                        } else if (name->name == "random_boolean") {
                            result = boolean_type;
                        } else if (name->name == "system_arguments") {
                            result = BType::array(string_type);
                        } else if (name->name == "system_environment") {
                            require_argument(0, string_type);
                            result = string_type;
                        } else if (name->name == "system_platform" ||
                                   name->name == "system_runtime") {
                            result = string_type;
                        } else if (name->name == "system_exit") {
                            require_argument(0, integer_type);
                            result = BType::primitive("Void");
                        } else if (name->name == "test_register") {
                            require_argument(0, string_type);
                            result = BType::primitive("Void");
                        } else if (name->name == "test_assert") {
                            require_argument(0, boolean_type);
                            result = BType::primitive("Void");
                        } else if (name->name == "test_run") {
                            result = boolean_type;
                        } else if (name->name == "test_report") {
                            result = BType::primitive("Void");
                        } else if (name->name == "array_size") {
                            if (!arguments.empty() &&
                                arguments[0].kind != TypeKind::Array &&
                                arguments[0].kind != TypeKind::Unknown) {
                                error(call->span, "B4036",
                                      "array_size expects an Array");
                            }
                            result = integer_type;
                        } else if (name->name == "array_set" ||
                                   name->name == "array_push") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Array &&
                                !arguments[0].arguments.empty()) {
                                if (arguments[0].arguments[0].kind ==
                                    TypeKind::Unknown) {
                                    error(call->span, "B4043",
                                          "array operations require a declared "
                                          "Array<Element> type");
                                }
                                if (name->name == "array_set") {
                                    require_argument(1, integer_type);
                                    require_argument(2,
                                                    arguments[0].arguments[0]);
                                } else {
                                    require_argument(1,
                                                    arguments[0].arguments[0]);
                                }
                            } else if (!arguments.empty() &&
                                       arguments[0].kind != TypeKind::Unknown) {
                                error(call->span, "B4036",
                                      name->name + " expects an Array");
                            }
                            result = BType::primitive("Void");
                        } else if (name->name == "array_remove" ||
                                   name->name == "array_contains" ||
                                   name->name == "array_index_of" ||
                                   name->name == "array_copy") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Array &&
                                !arguments[0].arguments.empty()) {
                                if (arguments[0].arguments[0].kind ==
                                    TypeKind::Unknown) {
                                    error(call->span, "B4043",
                                          "array operations require a declared "
                                          "Array<Element> type");
                                }
                                if (name->name == "array_remove") {
                                    require_argument(1, integer_type);
                                    result = arguments[0].arguments[0];
                                } else if (name->name == "array_contains" ||
                                           name->name == "array_index_of") {
                                    require_argument(1,
                                                    arguments[0].arguments[0]);
                                    result = name->name == "array_contains"
                                        ? boolean_type : integer_type;
                                } else {
                                    result = arguments[0];
                                }
                            } else {
                                error(call->span, "B4036",
                                      name->name + " expects an Array");
                            }
                        } else if (name->name == "map_new") {
                            result = BType::kind_type("Map");
                            result.arguments = {
                                BType(TypeKind::Unknown, "Unknown", {}),
                                BType(TypeKind::Unknown, "Unknown", {})
                            };
                        } else if (name->name == "map_set" ||
                                   name->name == "map_get" ||
                                   name->name == "map_contains" ||
                                   name->name == "map_keys") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Kind &&
                                arguments[0].name == "Map" &&
                                arguments[0].arguments.size() == 2) {
                                if (arguments[0].arguments[0].kind ==
                                        TypeKind::Unknown ||
                                    arguments[0].arguments[1].kind ==
                                        TypeKind::Unknown) {
                                    error(call->span, "B4043",
                                          "map operations require a declared "
                                          "Map<Key, Value> type");
                                }
                                if (name->name != "map_keys") {
                                    require_argument(1,
                                                     arguments[0].arguments[0]);
                                }
                                if (name->name == "map_set") {
                                    require_argument(2,
                                                     arguments[0].arguments[1]);
                                }
                                if (name->name == "map_get") {
                                    result = arguments[0].arguments[1];
                                } else if (name->name == "map_contains") {
                                    result = boolean_type;
                                } else if (name->name == "map_keys") {
                                    result = BType::array(
                                        arguments[0].arguments[0]);
                                } else {
                                    result = BType::primitive("Void");
                                }
                            } else {
                                error(call->span, "B4036",
                                      name->name + " expects a Map value");
                            }
                        } else if (name->name == "map_remove" ||
                                   name->name == "map_copy") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Kind &&
                                arguments[0].name == "Map" &&
                                arguments[0].arguments.size() == 2) {
                                if (arguments[0].arguments[0].kind ==
                                        TypeKind::Unknown ||
                                    arguments[0].arguments[1].kind ==
                                        TypeKind::Unknown) {
                                    error(call->span, "B4043",
                                          "map operations require a declared "
                                          "Map<Key, Value> type");
                                }
                                if (name->name == "map_remove") {
                                    require_argument(
                                        1, arguments[0].arguments[0]);
                                    result = boolean_type;
                                } else {
                                    result = arguments[0];
                                }
                            } else {
                                error(call->span, "B4036",
                                      name->name + " expects a Map value");
                            }
                        } else if (name->name == "set_new") {
                            result = BType::kind_type("Set");
                            result.arguments = {
                                BType(TypeKind::Unknown, "Unknown", {})
                            };
                        } else if (name->name == "set_add" ||
                                   name->name == "set_contains" ||
                                   name->name == "set_items" ||
                                   name->name == "set_remove" ||
                                   name->name == "set_copy") {
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Kind &&
                                arguments[0].name == "Set" &&
                                arguments[0].arguments.size() == 1) {
                                if (arguments[0].arguments[0].kind ==
                                    TypeKind::Unknown) {
                                    error(call->span, "B4043",
                                          "set operations require a declared "
                                          "Set<Item> type");
                                }
                                if (name->name == "set_add" ||
                                    name->name == "set_contains" ||
                                    name->name == "set_remove") {
                                    require_argument(1,
                                                     arguments[0].arguments[0]);
                                }
                                if (name->name == "set_contains" ||
                                    name->name == "set_remove") {
                                    result = boolean_type;
                                } else if (name->name == "set_items") {
                                    result = BType::array(
                                        arguments[0].arguments[0]);
                                } else if (name->name == "set_copy") {
                                    result = arguments[0];
                                } else {
                                    result = BType::primitive("Void");
                                }
                            } else {
                                error(call->span, "B4036",
                                      name->name + " expects a Set value");
                            }
                        } else if (name->name == "collection_length") {
                            result = integer_type;
                        } else if (name->name == "collection_at") {
                            require_argument(1, integer_type);
                            if (!arguments.empty() &&
                                arguments[0].kind == TypeKind::Array &&
                                !arguments[0].arguments.empty()) {
                                result = arguments[0].arguments[0];
                            } else if (!arguments.empty() &&
                                       arguments[0].kind == TypeKind::Kind &&
                                       arguments[0].name == "Map" &&
                                       arguments[0].arguments.size() == 2) {
                                result = arguments[0].arguments[0];
                            } else if (!arguments.empty() &&
                                       arguments[0].kind == TypeKind::Kind &&
                                       arguments[0].name == "Set" &&
                                       !arguments[0].arguments.empty()) {
                                result = arguments[0].arguments[0];
                            }
                        }
                        return result;
                    }
                    error(name->span, "B4027",
                          "undefined function '" + name->name + "'");
                    return BType(TypeKind::Unknown, "Unknown", {});
                }
                if (binding->type.kind != TypeKind::Function) {
                    error(call->span, "B4028",
                          "'" + name->name + "' is not a function/deed");
                    return BType(TypeKind::Unknown, "Unknown", {});
                }
                std::size_t parameter_count = binding->type.arguments.size() - 1;
                if (call->arguments.size() != parameter_count) {
                    error(call->span, "B4029",
                          "deed '" + name->name + "' expects " +
                          std::to_string(parameter_count) +
                          " arguments, got " +
                          std::to_string(call->arguments.size()));
                }
                std::size_t count =
                    call->arguments.size() < parameter_count
                        ? call->arguments.size() : parameter_count;
                for (std::size_t i = 0; i < count; ++i) {
                    BType actual = expression_type(*call->arguments[i]);
                    BType expected = binding->type.arguments[i];
                    if (!TypeCompatibility::compatible(expected, actual)) {
                        error(call->span, "B4030",
                              "argument " + std::to_string(i + 1) +
                              " to deed '" + name->name +
                              "' requires " + expected.display() +
                              ", got " + actual.display());
                    }
                }
                for (std::size_t i = count; i < call->arguments.size(); ++i) {
                    expression_type(*call->arguments[i]);
                }
                return binding->type.arguments.back();
            }
            BType callable = expression_type(*call->callee);
            for (auto& argument : call->arguments) expression_type(*argument);
            if (callable.kind != TypeKind::Function &&
                callable.kind != TypeKind::Unknown) {
                error(call->span, "B4028",
                      "expression is not callable");
                return BType(TypeKind::Unknown, "Unknown", {});
            }
            return callable.kind == TypeKind::Function
                ? callable.arguments.back()
                : callable;
        }
        if (auto member = dynamic_cast<MemberExpression*>(&expression)) {
            BType object = expression_type(*member->object);
            return resolve_record_member(object, member->member, member->span);
        }
        if (auto index = dynamic_cast<IndexExpression*>(&expression)) {
            BType object = expression_type(*index->object);
            BType index_type = expression_type(*index->index);
            if (object.kind == TypeKind::Array &&
                !object.arguments.empty()) {
                if (object.arguments[0].kind == TypeKind::Unknown) {
                    error(index->span, "B4043",
                          "array indexing requires a declared Array<Element> type");
                }
                if (index_type.kind != TypeKind::Unknown &&
                    index_type.kind != TypeKind::Integer) {
                    error(index->span, "B4031",
                          "array index must be Integer");
                }
                return object.arguments[0];
            }
            if (object.kind == TypeKind::Kind && object.name == "Map" &&
                object.arguments.size() == 2) {
                if (object.arguments[0].kind == TypeKind::Unknown ||
                    object.arguments[1].kind == TypeKind::Unknown) {
                    error(index->span, "B4043",
                          "map indexing requires a declared Map<Key, Value> type");
                }
                if (!TypeCompatibility::compatible(
                        object.arguments[0], index_type)) {
                    error(index->span, "B4041",
                          "map index requires key type " +
                          object.arguments[0].display() + ", got " +
                          index_type.display());
                }
                return object.arguments[1];
            }
            if (object.kind != TypeKind::Unknown) {
                error(index->span, "B4032",
                      "cannot index type " + object.display());
            }
            return BType(TypeKind::Unknown, "Unknown", {});
        }
        return BType(TypeKind::Unknown, "Unknown", {});
}

} // namespace bhasa
