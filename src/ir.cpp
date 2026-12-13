#include "bhasa/ir.hpp"
#include "bhasa/runtime.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace bhasa {

namespace {

std::string opcode_name(IrOpcode opcode) {
    switch (opcode) {
        case IrOpcode::MarkConst: return "mark.const";
        case IrOpcode::CopyValue: return "copy.value";
        case IrOpcode::Arithmetic: return "arith.calc";
        case IrOpcode::Compare: return "compare.test";
        case IrOpcode::LocalPut: return "thread.put";
        case IrOpcode::LocalGet: return "thread.get";
        case IrOpcode::ArrayMake: return "array.weave";
        case IrOpcode::ArrayGet: return "array.fetch";
        case IrOpcode::ArraySet: return "array.place";
        case IrOpcode::DeedCall: return "deed.invoke";
        case IrOpcode::BranchTest: return "branch.test";
        case IrOpcode::Jump: return "band.jump";
        case IrOpcode::YieldResult: return "deed.yield";
        case IrOpcode::ReturnVoid: return "deed.finish";
        case IrOpcode::Label: return "band.label";
        case IrOpcode::ThrowMark: return "error.mark";
    }
    return "unknown";
}

std::string btype_name(const BType& type) {
    return type.display();
}

std::size_t count_control_blocks(const Band* band) {
    if (!band) return 0;
    std::size_t count = 0;
    for (const auto& statement : band->statements) {
        if (const auto* when =
                dynamic_cast<const WhenStatement*>(statement.get())) {
            count += 3 + count_control_blocks(when->then_band.get()) +
                     count_control_blocks(when->otherwise_band.get());
        } else if (const auto* repeat =
                       dynamic_cast<const RepeatStatement*>(statement.get())) {
            count += 3 + count_control_blocks(repeat->body.get());
        } else if (const auto* loop =
                       dynamic_cast<const WhileStatement*>(statement.get())) {
            count += 3 + count_control_blocks(loop->body.get());
        } else if (const auto* loop =
                       dynamic_cast<const ForStatement*>(statement.get())) {
            count += 3 + count_control_blocks(loop->body.get());
        }
    }
    return count;
}

bool ir_block_terminated(const IrBlock& block) {
    if (block.instructions.empty()) return false;
    const IrOpcode opcode = block.instructions.back().opcode;
    return opcode == IrOpcode::Jump ||
           opcode == IrOpcode::BranchTest ||
           opcode == IrOpcode::YieldResult ||
           opcode == IrOpcode::ReturnVoid ||
           opcode == IrOpcode::ThrowMark;
}

} // namespace

IrLowerer::IrLowerer(SourceText source, const ModuleDocument& module)
    : source_(std::move(source)), module_(module) {}

void IrLowerer::error(const SourceSpan& span, const std::string& code,
                     const std::string& message) {
    diagnostics_.push_back({
        Severity::Error, "ir", code, message, source_.path,
        span.line, span.column, span.length == 0 ? 1 : span.length
    });
}

IrValue IrLowerer::new_register(BType type) {
    return {IrValueKind::Register, "thread.value", register_id_++, std::move(type)};
}

IrValue IrLowerer::local_value(const std::string& name) {
    auto found = local_ids_.find(name);
    if (found == local_ids_.end()) {
        std::size_t id = local_id_++;
        local_ids_[name] = id;
    }
    BType type = locals_.count(name)
        ? locals_[name]
        : BType(TypeKind::Unknown, "Unknown", {});
    return {IrValueKind::Local, name, local_ids_[name], type};
}

std::string IrLowerer::new_block_name(const std::string& role) {
    return role + "." + std::to_string(block_id_++);
}

IrBlock& IrLowerer::current_block(IrFunction& function) {
    if (function.blocks.empty()) {
        function.blocks.push_back({
            new_block_name("band.entry"), SourceSpan{}, {}
        });
    }
    return function.blocks.back();
}

BType IrLowerer::resolve_type(const TypeNode& type) {
    if (type.optional || type.name == "Maybe") {
        BType element = type.arguments.empty()
            ? BType(TypeKind::Unknown, "Unknown", {})
            : resolve_type(*type.arguments[0]);
        return BType::optional(element);
    }
    if (type.name == "Array" || type.name == "Seq") {
        BType element = type.arguments.empty()
            ? BType(TypeKind::Unknown, "Unknown", {})
            : resolve_type(*type.arguments[0]);
        return BType::array(element);
    }
    if (type.name == "Map" || type.name == "Set") {
        BType collection = BType::kind_type(type.name);
        for (const auto& argument : type.arguments) {
            collection.arguments.push_back(resolve_type(*argument));
        }
        return collection;
    }
    if (type.name == "Integer" || type.name == "Decimal" ||
        type.name == "Boolean" || type.name == "Character" ||
        type.name == "String" || type.name == "Void") {
        return BType::primitive(type.name);
    }
    if (type.arguments.empty()) return BType::record(type.name);
    BType kind = BType::kind_type(type.name);
    for (const auto& argument : type.arguments) {
        kind.arguments.push_back(resolve_type(*argument));
    }
    return kind;
}

BType IrLowerer::expression_type(Expression& expression) {
    if (auto literal = dynamic_cast<LiteralExpression*>(&expression)) {
        switch (literal->kind) {
            case LiteralExpression::Kind::Integer: return BType::primitive("Integer");
            case LiteralExpression::Kind::Decimal: return BType::primitive("Decimal");
            case LiteralExpression::Kind::String: return BType::primitive("String");
            case LiteralExpression::Kind::Character: return BType::primitive("Character");
            case LiteralExpression::Kind::Boolean: return BType::primitive("Boolean");
            case LiteralExpression::Kind::None: return BType{TypeKind::None, "None", {}};
        }
    }
    if (auto name = dynamic_cast<NameExpression*>(&expression)) {
        auto found = locals_.find(name->name);
        return found == locals_.end()
            ? BType(TypeKind::Unknown, "Unknown", {})
            : found->second;
    }
    if (auto array = dynamic_cast<ArrayExpression*>(&expression)) {
        BType element(TypeKind::Unknown, "Unknown", {});
        for (auto& item : array->elements) {
            BType item_type = expression_type(*item);
            if (element.kind == TypeKind::Unknown) element = item_type;
        }
        return BType::array(element);
    }
    if (auto unary = dynamic_cast<UnaryExpression*>(&expression)) {
        return expression_type(*unary->operand);
    }
    if (auto binary = dynamic_cast<BinaryExpression*>(&expression)) {
        if (binary->op == "==" || binary->op == "!=" ||
            binary->op == "<" || binary->op == "<=" ||
            binary->op == ">" || binary->op == ">=" ||
            binary->op == "&&" || binary->op == "||") {
            return BType::primitive("Boolean");
        }
        if (binary->op == "~>") return expression_type(*binary->right);
        return expression_type(*binary->left);
    }
    if (auto call = dynamic_cast<CallExpression*>(&expression)) {
        if (auto name = dynamic_cast<NameExpression*>(call->callee.get())) {
            for (const auto& declaration : module_.declarations) {
                if (const auto* record =
                        dynamic_cast<const RecordDeclaration*>(declaration.get());
                    record && record->name == name->name) {
                    return BType::record(record->name);
                }
            }
            if (runtime_native_id(name->name)) {
                if (name->name == "text_length" ||
                    name->name == "text_find" ||
                    name->name == "array_size" ||
                    name->name == "array_index_of" ||
                    name->name == "array_find" ||
                    name->name == "time_now" ||
                    name->name == "random_integer" ||
                    name->name == "text_compare" ||
                    name->name == "math_floor" ||
                    name->name == "math_ceil" ||
                    name->name == "math_round" ||
                    name->name == "collection_length") {
                    return BType::primitive("Integer");
                }
                if (name->name == "text_slice") {
                    return BType::primitive("String");
                }
                if (name->name == "to_integer") {
                    return BType::primitive("Integer");
                }
                if (name->name == "input" ||
                    name->name == "type_name" ||
                    name->name == "to_string" ||
                    name->name == "text_replace" ||
                    name->name == "text_trim" ||
                    name->name == "text_upper" ||
                    name->name == "text_lower" ||
                    name->name == "fs_read" ||
                    name->name == "fs_base_name" ||
                    name->name == "fs_dir_name" ||
                    name->name == "time_format" ||
                    name->name == "system_platform" ||
                    name->name == "system_environment" ||
                    name->name == "system_runtime") {
                    return BType::primitive("String");
                }
                if (name->name == "to_decimal" ||
                    name->name == "math_pi" ||
                    name->name == "math_sqrt" ||
                    name->name == "math_sin" ||
                    name->name == "math_cos" ||
                    name->name == "math_tan" ||
                    name->name == "math_log" ||
                    name->name == "math_exp" ||
                    name->name == "random_decimal" ||
                    name->name == "time_steady" ||
                    name->name == "time_from_millis") {
                    return BType::primitive("Decimal");
                }
                if (name->name == "text_contains" ||
                    name->name == "collection_equals" ||
                    name->name == "fs_exists" ||
                    name->name == "random_boolean" ||
                    name->name == "math_is_finite" ||
                    name->name == "math_is_integer" ||
                    name->name == "test_run") {
                    return BType::primitive("Boolean");
                }
                if (name->name == "text_split" ||
                    name->name == "fs_list" ||
                    name->name == "system_arguments" ||
                    name->name == "array_sort" ||
                    name->name == "map_keys_all" ||
                    name->name == "map_values_all" ||
                    name->name == "set_items_all") {
                    if (name->name == "text_split" ||
                        name->name == "fs_list" ||
                        name->name == "system_arguments") {
                        return BType::array(BType::primitive("String"));
                    }
                    if (!call->arguments.empty()) {
                        BType collection = expression_type(*call->arguments[0]);
                        if (name->name == "array_sort" &&
                            collection.kind == TypeKind::Array) return collection;
                        if (!collection.arguments.empty()) {
                            return BType::array(collection.arguments[0]);
                        }
                    }
                }
                if (name->name == "map_contains" ||
                    name->name == "map_remove" ||
                    name->name == "set_contains" ||
                    name->name == "set_remove" ||
                    name->name == "array_contains") {
                    return BType::primitive("Boolean");
                }
                if (name->name == "map_new") {
                    BType type = BType::kind_type("Map");
                    type.arguments = {
                        BType(TypeKind::Unknown, "Unknown", {}),
                        BType(TypeKind::Unknown, "Unknown", {})
                    };
                    return type;
                }
                if (name->name == "set_new") {
                    BType type = BType::kind_type("Set");
                    type.arguments = {
                        BType(TypeKind::Unknown, "Unknown", {})
                    };
                    return type;
                }
                if (name->name == "map_keys" ||
                    name->name == "set_items") {
                    if (!call->arguments.empty()) {
                        BType collection =
                            expression_type(*call->arguments[0]);
                        if (!collection.arguments.empty()) {
                            return BType::array(collection.arguments[0]);
                        }
                    }
                }
                if ((name->name == "map_get" ||
                     name->name == "map_copy" ||
                     name->name == "array_copy" ||
                     name->name == "set_copy") &&
                    !call->arguments.empty()) {
                    BType map = expression_type(*call->arguments[0]);
                    if (name->name == "map_get" &&
                        map.kind == TypeKind::Kind && map.name == "Map" &&
                        map.arguments.size() == 2) {
                        return map.arguments[1];
                    }
                    return map;
                }
                if ((name->name == "array_remove") &&
                    !call->arguments.empty()) {
                    BType array = expression_type(*call->arguments[0]);
                    return array.kind == TypeKind::Array &&
                           !array.arguments.empty()
                        ? array.arguments[0]
                        : BType(TypeKind::Unknown, "Unknown", {});
                }
                if (name->name == "collection_at" &&
                    !call->arguments.empty()) {
                    BType collection = expression_type(*call->arguments[0]);
                    if (collection.kind == TypeKind::Array &&
                        !collection.arguments.empty()) {
                        return collection.arguments[0];
                    }
                    if (collection.kind == TypeKind::Kind &&
                        collection.name == "Map" &&
                        !collection.arguments.empty()) {
                        return collection.arguments[0];
                    }
                    if (collection.kind == TypeKind::Kind &&
                        collection.name == "Set" &&
                        !collection.arguments.empty()) {
                        return collection.arguments[0];
                    }
                }
                return BType::primitive("Void");
            }
        }
        for (const auto& declaration : module_.declarations) {
            if (auto deed = dynamic_cast<const DeedDeclaration*>(declaration.get())) {
                if (auto name =
                        dynamic_cast<NameExpression*>(call->callee.get())) {
                    if (name->name == deed->name) {
                        return deed->return_type
                            ? resolve_type(*deed->return_type)
                            : BType::primitive("Void");
                    }
                }
            }
        }
        return BType(TypeKind::Unknown, "Unknown", {});
    }
    if (auto index = dynamic_cast<IndexExpression*>(&expression)) {
        BType object = expression_type(*index->object);
        if (object.kind == TypeKind::Array && !object.arguments.empty()) {
            return object.arguments[0];
        }
        if (object.kind == TypeKind::Kind && object.name == "Map" &&
            object.arguments.size() == 2) {
            return object.arguments[1];
        }
        return BType(TypeKind::Unknown, "Unknown", {});
    }
    if (auto member = dynamic_cast<MemberExpression*>(&expression)) {
        BType object = expression_type(*member->object);
        for (const auto& declaration : module_.declarations) {
            if (auto record =
                    dynamic_cast<const RecordDeclaration*>(declaration.get())) {
                if (record->name == object.name) {
                    for (const auto& field : record->fields) {
                        if (field.name == member->member) {
                            return field.type
                                ? resolve_type(*field.type)
                                : BType(TypeKind::Unknown, "Unknown", {});
                        }
                    }
                }
            }
        }
    }
    return BType(TypeKind::Unknown, "Unknown", {});
}

IrValue IrLowerer::lower_expression(Expression& expression,
                                    IrFunction& function,
                                    IrBlock& block) {
    if (auto literal = dynamic_cast<LiteralExpression*>(&expression)) {
        BType type = expression_type(expression);
        IrValue result = new_register(type);
        block.instructions.push_back({
            IrOpcode::MarkConst, "literal", {},
            result, expression.span
        });
        block.instructions.back().operands.push_back({
            IrValueKind::Constant, literal->text, 0, type
        });
        return result;
    }
    if (auto name = dynamic_cast<NameExpression*>(&expression)) {
        BType type = expression_type(expression);
        IrValue result = new_register(type);
        block.instructions.push_back({
            IrOpcode::LocalGet, "read", {local_value(name->name)},
            result, name->span
        });
        return result;
    }
    if (auto array = dynamic_cast<ArrayExpression*>(&expression)) {
        BType type = expression_type(expression);
        std::vector<IrValue> items;
        for (auto& item : array->elements) {
            items.push_back(lower_expression(*item, function, block));
        }
        IrValue result = new_register(type);
        block.instructions.push_back({
            IrOpcode::ArrayMake, "make", std::move(items),
            result, array->span
        });
        return result;
    }
    if (auto unary = dynamic_cast<UnaryExpression*>(&expression)) {
        IrValue operand = lower_expression(*unary->operand, function, block);
        IrValue result = new_register(operand.type);
        block.instructions.push_back({
            IrOpcode::Arithmetic, unary->op, {operand},
            result, unary->span
        });
        return result;
    }
    if (auto binary = dynamic_cast<BinaryExpression*>(&expression)) {
        IrValue left = lower_expression(*binary->left, function, block);
        IrValue right = lower_expression(*binary->right, function, block);
        BType type = expression_type(expression);
        IrValue result = new_register(type);
        IrOpcode opcode =
            binary->op == "==" || binary->op == "!=" ||
            binary->op == "<" || binary->op == "<=" ||
            binary->op == ">" || binary->op == ">=" ||
            binary->op == "&&" || binary->op == "||"
                ? IrOpcode::Compare
                : IrOpcode::Arithmetic;
        block.instructions.push_back({
            opcode, binary->op, {left, right},
            result, binary->span
        });
        return result;
    }
    if (auto call = dynamic_cast<CallExpression*>(&expression)) {
        std::vector<IrValue> arguments;
        std::string deed_name =
            call->callee && dynamic_cast<NameExpression*>(call->callee.get())
                ? dynamic_cast<NameExpression*>(call->callee.get())->name
                : "<expression>";
        const RecordDeclaration* record_constructor = nullptr;
        if (call->callee && dynamic_cast<NameExpression*>(call->callee.get())) {
            for (const auto& declaration : module_.declarations) {
                const auto* record =
                    dynamic_cast<const RecordDeclaration*>(declaration.get());
                if (record && record->name == deed_name) {
                    record_constructor = record;
                    break;
                }
            }
        }
        for (auto& argument : call->arguments) {
            arguments.push_back(lower_expression(*argument, function, block));
        }
        BType type = expression_type(expression);
        IrValue result = new_register(type);
        if (record_constructor) {
            deed_name = "@record_make:" + record_constructor->name;
            for (const auto& field : record_constructor->fields) {
                deed_name += "|" + field.name;
            }
        }
        block.instructions.push_back({
            IrOpcode::DeedCall, deed_name, std::move(arguments),
            result, call->span
        });
        return result;
    }
    if (auto member = dynamic_cast<MemberExpression*>(&expression)) {
        IrValue object = lower_expression(*member->object, function, block);
        IrValue field_name{
            IrValueKind::Constant, member->member, 0,
            BType::primitive("String")
        };
        IrValue result = new_register(expression_type(expression));
        block.instructions.push_back({
            IrOpcode::DeedCall, "@record_get", {object, field_name},
            result, member->span
        });
        return result;
    }
    if (auto index = dynamic_cast<IndexExpression*>(&expression)) {
        IrValue object = lower_expression(*index->object, function, block);
        IrValue index_value = lower_expression(*index->index, function, block);
        BType type = expression_type(expression);
        IrValue result = new_register(type);
        if (object.type.kind == TypeKind::Kind &&
            object.type.name == "Map") {
            block.instructions.push_back({
                IrOpcode::DeedCall, "@map_get", {object, index_value},
                result, index->span
            });
        } else {
            block.instructions.push_back({
                IrOpcode::ArrayGet, "fetch", {object, index_value},
                result, index->span
            });
        }
        return result;
    }
    return new_register(BType(TypeKind::Unknown, "Unknown", {}));
}

IrBlock* IrLowerer::lower_statement(Statement& statement,
                                    IrFunction& function,
                                    IrBlock& block) {
    if (auto bind = dynamic_cast<BindStatement*>(&statement)) {
        if (bind->value) {
            IrValue value = lower_expression(*bind->value, function, block);
            BType type = bind->type
                ? resolve_type(*bind->type)
                : value.type;
            locals_[bind->name] = type;
            IrValue local = local_value(bind->name);
            block.instructions.push_back({
                IrOpcode::LocalPut, "bind", {value},
                local, bind->span
            });
        }
    } else if (auto yield = dynamic_cast<YieldStatement*>(&statement)) {
        if (yield->value) {
            IrValue value = lower_expression(*yield->value, function, block);
            block.instructions.push_back({
                IrOpcode::YieldResult, "yield", {value},
                new_register(value.type), yield->span
            });
        }
    } else if (auto ret = dynamic_cast<ReturnStatement*>(&statement)) {
        if (ret->value) {
            IrValue value = lower_expression(*ret->value, function, block);
            block.instructions.push_back({
                IrOpcode::YieldResult, "return", {value},
                new_register(value.type), ret->span
            });
        } else {
            block.instructions.push_back({
                IrOpcode::ReturnVoid, "finish", {},
                new_register(BType::primitive("Void")), ret->span
            });
        }
    } else if (auto show = dynamic_cast<ShowStatement*>(&statement)) {
        if (show->value) {
            IrValue value = lower_expression(*show->value, function, block);
            block.instructions.push_back({
                IrOpcode::DeedCall, "@show", {value},
                new_register(BType::primitive("Void")), show->span
            });
        }
    } else if (auto when = dynamic_cast<WhenStatement*>(&statement)) {
        IrValue condition = lower_expression(*when->condition, function, block);
        std::string then_name = new_block_name("band.when");
        std::string otherwise_name = new_block_name("band.otherwise");
        std::string join_name = new_block_name("band.join");

        block.instructions.push_back({
            IrOpcode::BranchTest, "when", {condition,
                {IrValueKind::Constant, then_name, 0, BType::primitive("String")},
                {IrValueKind::Constant, otherwise_name, 0, BType::primitive("String")}},
            new_register(BType::primitive("Void")), when->span
        });

        IrBlock then_block{then_name, when->then_band ? when->then_band->span : when->span, {}};
        function.blocks.push_back(then_block);
        IrBlock& then_ref = function.blocks.back();
        IrBlock* then_end = when->then_band
            ? lower_band(*when->then_band, function, then_ref)
            : &then_ref;
        const bool then_falls_through = !ir_block_terminated(*then_end);
    if (then_falls_through) {
            then_end->instructions.push_back({
                IrOpcode::Jump, "join",
                {{IrValueKind::Constant, join_name, 0,
                  BType::primitive("String")}},
                new_register(BType::primitive("Void")), when->span
            });
        }

        IrBlock otherwise_block{otherwise_name, when->otherwise_band ? when->otherwise_band->span : when->span, {}};
        function.blocks.push_back(otherwise_block);
        IrBlock& otherwise_ref = function.blocks.back();
        IrBlock* otherwise_end = when->otherwise_band
            ? lower_band(*when->otherwise_band, function, otherwise_ref)
            : &otherwise_ref;
        const bool otherwise_falls_through = !ir_block_terminated(*otherwise_end);
    if (otherwise_falls_through) {
            otherwise_end->instructions.push_back({
                IrOpcode::Jump, "join",
                {{IrValueKind::Constant, join_name, 0,
                  BType::primitive("String")}},
                new_register(BType::primitive("Void")), when->span
            });
        }

        if (!then_falls_through && !otherwise_falls_through) {
            return nullptr;
        }

        function.blocks.push_back({
            join_name, when->span, {}
        });
        return &function.blocks.back();
    } else if (auto repeat = dynamic_cast<RepeatStatement*>(&statement)) {
        IrValue count = lower_expression(*repeat->count, function, block);
        std::string header = new_block_name("loop.header");
        std::string body = new_block_name("loop.body");
        std::string exit = new_block_name("loop.exit");
        block.instructions.push_back({
            IrOpcode::Jump, "repeat.header",
            {{IrValueKind::Constant, header, 0, BType::primitive("String")}},
            new_register(BType::primitive("Void")), repeat->span
        });
        IrBlock header_block{header, repeat->span, {
            {IrOpcode::BranchTest, "repeat", {count,
                {IrValueKind::Constant, body, 0, BType::primitive("String")},
                {IrValueKind::Constant, exit, 0, BType::primitive("String")}},
             new_register(BType::primitive("Void")), repeat->span}
        }};
        function.blocks.push_back(header_block);
        function.blocks.push_back({body, repeat->body ? repeat->body->span : repeat->span, {}});
        IrBlock* body_end = repeat->body
            ? lower_band(*repeat->body, function, function.blocks.back())
            : &function.blocks.back();
        if (!ir_block_terminated(*body_end)) {
            body_end->instructions.push_back({
                IrOpcode::Jump, "loop", {
                    {IrValueKind::Constant, header, 0,
                     BType::primitive("String")}
                },
                new_register(BType::primitive("Void")), repeat->span
            });
        }
        function.blocks.push_back({exit, repeat->span, {}});
        return &function.blocks.back();
    } else if (auto while_statement = dynamic_cast<WhileStatement*>(&statement)) {
        std::string header = new_block_name("while.header");
        std::string body = new_block_name("while.body");
        std::string exit = new_block_name("while.exit");
        block.instructions.push_back({
            IrOpcode::Jump, "header",
            {{IrValueKind::Constant, header, 0, BType::primitive("String")}},
            new_register(BType::primitive("Void")), while_statement->span
        });

        // A while condition must be evaluated on every trip through the
        // header, not once before entering the loop. Otherwise the branch
        // observes a stale register and may never terminate after locals change.
        IrBlock header_block{header, while_statement->span, {}};
        IrValue condition = lower_expression(
            *while_statement->condition, function, header_block);
        header_block.instructions.push_back({
            IrOpcode::BranchTest, "while", {condition,
                {IrValueKind::Constant, body, 0, BType::primitive("String")},
                {IrValueKind::Constant, exit, 0, BType::primitive("String")}},
            new_register(BType::primitive("Void")), while_statement->span
        });
        function.blocks.push_back(std::move(header_block));
        function.blocks.push_back({body, while_statement->body ? while_statement->body->span : while_statement->span, {}});
        IrBlock* body_end = while_statement->body
            ? lower_band(*while_statement->body, function, function.blocks.back())
            : &function.blocks.back();
        if (!ir_block_terminated(*body_end)) {
            body_end->instructions.push_back({
                IrOpcode::Jump, "header",
                {{IrValueKind::Constant, header, 0,
                  BType::primitive("String")}},
                new_register(BType::primitive("Void")), while_statement->span
            });
        }
        function.blocks.push_back({exit, while_statement->span, {}});
        return &function.blocks.back();
    } else if (auto for_statement = dynamic_cast<ForStatement*>(&statement)) {
        IrValue collection =
            lower_expression(*for_statement->collection, function, block);
        BType collection_type = collection.type;
        BType item_type(TypeKind::Unknown, "Unknown", {});
        if (collection_type.kind == TypeKind::Array &&
            !collection_type.arguments.empty()) {
            item_type = collection_type.arguments[0];
        } else if (collection_type.kind == TypeKind::Kind &&
                   collection_type.name == "Map" &&
                   !collection_type.arguments.empty()) {
            item_type = collection_type.arguments[0];
        } else if (collection_type.kind == TypeKind::Kind &&
                   collection_type.name == "Set" &&
                   !collection_type.arguments.empty()) {
            item_type = collection_type.arguments[0];
        }

        IrValue length = new_register(BType::primitive("Integer"));
        block.instructions.push_back({
            IrOpcode::DeedCall, "collection_length", {collection},
            length, for_statement->span
        });
        const std::string index_name =
            "__bhasa_for_index_" + std::to_string(block_id_++);
        locals_[index_name] = BType::primitive("Integer");
        IrValue zero = new_register(BType::primitive("Integer"));
        block.instructions.push_back({
            IrOpcode::MarkConst, "literal",
            {{IrValueKind::Constant, "0", 0, BType::primitive("Integer")}},
            zero, for_statement->span
        });
        block.instructions.push_back({
            IrOpcode::LocalPut, "for.init", {zero},
            local_value(index_name), for_statement->span
        });

        const std::string header_name = new_block_name("for.header");
        const std::string body_name = new_block_name("for.body");
        const std::string exit_name = new_block_name("for.exit");
        block.instructions.push_back({
            IrOpcode::Jump, "for.header",
            {{IrValueKind::Constant, header_name, 0,
              BType::primitive("String")}},
            new_register(BType::primitive("Void")), for_statement->span
        });

        IrBlock header_block{header_name, for_statement->span, {}};
        IrValue current_index = new_register(BType::primitive("Integer"));
        header_block.instructions.push_back({
            IrOpcode::LocalGet, "for.index", {local_value(index_name)},
            current_index, for_statement->span
        });
        IrValue condition = new_register(BType::primitive("Boolean"));
        header_block.instructions.push_back({
            IrOpcode::Compare, "<", {current_index, length},
            condition, for_statement->span
        });
        header_block.instructions.push_back({
            IrOpcode::BranchTest, "for",
            {condition,
             {IrValueKind::Constant, body_name, 0, BType::primitive("String")},
             {IrValueKind::Constant, exit_name, 0, BType::primitive("String")}},
            new_register(BType::primitive("Void")), for_statement->span
        });

        auto prior_iterator = locals_.find(for_statement->name);
        const bool had_prior_iterator = prior_iterator != locals_.end();
        BType prior_iterator_type = had_prior_iterator
            ? prior_iterator->second
            : BType(TypeKind::Unknown, "Unknown", {});
        locals_[for_statement->name] = item_type;
        function.blocks.push_back(std::move(header_block));
        function.blocks.push_back({
            body_name,
            for_statement->body ? for_statement->body->span
                                : for_statement->span,
            {}
        });
        function.blocks.push_back({exit_name, for_statement->span, {}});
        IrBlock* body_block = &function.blocks[function.blocks.size() - 2];
        IrBlock* exit_block = &function.blocks.back();
        IrValue item_index = new_register(BType::primitive("Integer"));
        body_block->instructions.push_back({
            IrOpcode::LocalGet, "for.index", {local_value(index_name)},
            item_index, for_statement->span
        });
        IrValue item = new_register(item_type);
        if (collection_type.kind == TypeKind::Array) {
            body_block->instructions.push_back({
                IrOpcode::ArrayGet, "fetch", {collection, item_index},
                item, for_statement->span
            });
        } else {
            body_block->instructions.push_back({
                IrOpcode::DeedCall, "collection_at", {collection, item_index},
                item, for_statement->span
            });
        }
        body_block->instructions.push_back({
            IrOpcode::LocalPut, "for.item", {item},
            local_value(for_statement->name), for_statement->span
        });
        IrBlock* body_end = for_statement->body
            ? lower_band(*for_statement->body, function, *body_block)
            : body_block;
        if (had_prior_iterator) {
            locals_[for_statement->name] = prior_iterator_type;
        } else {
            locals_.erase(for_statement->name);
        }
        if (!ir_block_terminated(*body_end)) {
            IrValue previous_index = new_register(BType::primitive("Integer"));
            body_end->instructions.push_back({
                IrOpcode::LocalGet, "for.index", {local_value(index_name)},
                previous_index, for_statement->span
            });
            IrValue one = new_register(BType::primitive("Integer"));
            body_end->instructions.push_back({
                IrOpcode::MarkConst, "literal",
                {{IrValueKind::Constant, "1", 0,
                  BType::primitive("Integer")}},
                one, for_statement->span
            });
            IrValue next_index = new_register(BType::primitive("Integer"));
            body_end->instructions.push_back({
                IrOpcode::Arithmetic, "+", {previous_index, one},
                next_index, for_statement->span
            });
            body_end->instructions.push_back({
                IrOpcode::LocalPut, "for.increment", {next_index},
                local_value(index_name), for_statement->span
            });
            body_end->instructions.push_back({
                IrOpcode::Jump, "for.header",
                {{IrValueKind::Constant, header_name, 0,
                  BType::primitive("String")}},
                new_register(BType::primitive("Void")), for_statement->span
            });
        }
        return exit_block;
    } else if (auto expression =
                   dynamic_cast<ExpressionStatement*>(&statement)) {
        if (expression->expression) {
            lower_expression(*expression->expression, function, block);
        }
    } else if (auto spawn = dynamic_cast<SpawnStatement*>(&statement)) {
        if (spawn->task) lower_expression(*spawn->task, function, block);
    } else if (auto await = dynamic_cast<AwaitStatement*>(&statement)) {
        if (await->task) lower_expression(*await->task, function, block);
    } else if (auto attempt = dynamic_cast<AttemptStatement*>(&statement)) {
        if (attempt->attempt_band) lower_band(*attempt->attempt_band, function, block);
        if (attempt->recovery_band) lower_band(*attempt->recovery_band, function, block);
        if (attempt->finally_band) lower_band(*attempt->finally_band, function, block);
    }
    return nullptr;
}

IrBlock* IrLowerer::lower_band(Band& band, IrFunction& function,
                               IrBlock& block) {
    IrBlock* current = &block;
    for (auto& statement : band.statements) {
        if (ir_block_terminated(*current)) break;
        if (IrBlock* continuation =
                lower_statement(*statement, function, *current)) {
            current = continuation;
        }
    }
    return current;
}

IrModule IrLowerer::lower() {
    ir_.module_name = module_.module_name;

    for (const auto& declaration : module_.declarations) {
        if (auto deed = dynamic_cast<const DeedDeclaration*>(declaration.get())) {
            IrFunction function;
            function.name = deed->name;
            function.result_type = deed->return_type
                ? resolve_type(*deed->return_type)
                : BType::primitive("Void");
            function.span = deed->span;
            function.blocks.reserve(
                1 + count_control_blocks(deed->body.get()));
            for (const auto& parameter : deed->parameters) {
                BType type = parameter.type
                    ? resolve_type(*parameter.type)
                    : BType(TypeKind::Unknown, "Unknown", {});
                locals_[parameter.name] = type;
                function.parameters.push_back({parameter.name, type});
            }
            function.blocks.push_back({
                new_block_name("deed.entry"), deed->span, {}
            });
            current_result_ = function.result_type;
            if (deed->body) {
                lower_band(*deed->body, function, function.blocks.back());
            }
            ir_.functions.push_back(std::move(function));
        }
    }

    for (const auto& declaration : module_.declarations) {
        if (auto bind = dynamic_cast<const BindDeclaration*>(declaration.get())) {
            auto main = std::find_if(ir_.functions.begin(), ir_.functions.end(),
                [](const IrFunction& function) {
                    return function.name == "main";
                });
            if (main == ir_.functions.end()) {
                IrFunction function;
                function.name = "main";
                function.result_type = BType::primitive("Void");
                function.span = bind->span;
                function.blocks.push_back({
                    new_block_name("main.entry"), bind->span, {}
                });
                ir_.functions.push_back(std::move(function));
                main = ir_.functions.end() - 1;
            }
            if (bind->value) {
                IrBlock& block = main->blocks.front();
                IrValue value = lower_expression(*bind->value, *main, block);
                BType type = bind->type
                    ? resolve_type(*bind->type)
                    : value.type;
                locals_[bind->name] = type;
                block.instructions.push_back({
                    IrOpcode::LocalPut, "bind", {value},
                    local_value(bind->name), bind->span
                });
            }
        }
    }

    for (const auto& declaration : module_.declarations) {
        if (auto entry = dynamic_cast<const EntryDeclaration*>(declaration.get())) {
            auto main = std::find_if(ir_.functions.begin(), ir_.functions.end(),
                [](const IrFunction& function) {
                    return function.name == "main";
                });
            if (main == ir_.functions.end()) {
                IrFunction function;
                function.name = "main";
                function.result_type = BType::primitive("Void");
                function.span = entry->span;
                function.blocks.push_back({
                    new_block_name("main.entry"), entry->span, {}
                });
                ir_.functions.push_back(std::move(function));
                main = ir_.functions.end() - 1;
            } else {
                main->span = entry->span;
            }
            if (entry->body) {
                main->blocks.reserve(
                    main->blocks.size() +
                    count_control_blocks(entry->body.get()));
                lower_band(*entry->body, *main, main->blocks.front());
            }
        }
    }

    for (auto& function : ir_.functions) {
        if (function.result_type.kind != TypeKind::Void) continue;
        for (auto& block : function.blocks) {
            bool terminated = !block.instructions.empty();
            if (terminated) {
                IrOpcode opcode = block.instructions.back().opcode;
                terminated = opcode == IrOpcode::Jump ||
                             opcode == IrOpcode::BranchTest ||
                             opcode == IrOpcode::YieldResult ||
                             opcode == IrOpcode::ReturnVoid ||
                             opcode == IrOpcode::ThrowMark;
            }
            if (!terminated) {
                block.instructions.push_back({
                    IrOpcode::ReturnVoid, "finish", {},
                    new_register(BType::primitive("Void")),
                    block.span
                });
            }
        }
    }

    return ir_;
}

std::string IrLowerer::print() const {
    std::ostringstream output;
    output << "strand module " << ir_.module_name << "\n";
    for (const auto& function : ir_.functions) {
        output << "deed " << function.name << "(";
        for (std::size_t i = 0; i < function.parameters.size(); ++i) {
            if (i != 0) output << ", ";
            output << function.parameters[i].first << ": "
                   << btype_name(function.parameters[i].second);
        }
        output << ") -> " << btype_name(function.result_type) << "\n";
        for (const auto& block : function.blocks) {
            output << "  band " << block.name << "\n";
            for (const auto& instruction : block.instructions) {
                output << "    " << opcode_name(instruction.opcode)
                       << " " << instruction.operation;
                for (const auto& operand : instruction.operands) {
                    output << " " << operand.text;
                    if (operand.kind == IrValueKind::Register) {
                        output << "%" << operand.id;
                    } else if (operand.kind == IrValueKind::Local) {
                        output << "$" << operand.id;
                    }
                }
                if (instruction.result.kind != IrValueKind::Register ||
                    instruction.result.type.kind != TypeKind::Void) {
                    output << " -> " << instruction.result.text;
                    if (instruction.result.kind == IrValueKind::Register) {
                        output << "%" << instruction.result.id;
                    }
                    output << ":" << btype_name(instruction.result.type);
                }
                output << "\n";
            }
        }
    }
    return output.str();
}

std::vector<Diagnostic> IrVerifier::verify(const IrModule& module,
                                          const SourceText& source) {
    std::vector<Diagnostic> diagnostics;
    auto error = [&](const SourceSpan& span, const std::string& code,
                     const std::string& message) {
        diagnostics.push_back({
            Severity::Error, "ir-verifier", code, message, source.path,
            span.line, span.column,
            span.length == 0 ? 1 : span.length
        });
    };

    if (module.module_name.empty()) {
        error(SourceSpan{0, 1, 1, 1}, "B5001",
              "IR module has no name");
    }

    std::unordered_map<std::string, const IrFunction*> signatures;
    for (const auto& function : module.functions) {
        if (function.name.empty()) {
            error(function.span, "B5002", "IR deed has no name");
        } else if (signatures.find(function.name) != signatures.end()) {
            error(function.span, "B5010",
                  "duplicate IR deed '" + function.name + "'");
        } else {
            signatures[function.name] = &function;
        }
        std::unordered_map<std::string, bool> parameter_names;
        for (const auto& parameter : function.parameters) {
            if (parameter.first.empty()) {
                error(function.span, "B5011",
                      "IR deed parameter has no name");
            } else if (parameter_names.find(parameter.first) != parameter_names.end()) {
                error(function.span, "B5011",
                      "duplicate IR deed parameter '" + parameter.first +
                      "' in deed '" + function.name + "'");
            } else {
                parameter_names[parameter.first] = true;
            }
        }
        if (function.result_type.kind == TypeKind::Unknown &&
            function.result_type.name == "Unknown") {
            error(function.span, "B5012",
                  "IR deed '" + function.name + "' has unknown result type");
        }
        if (function.blocks.empty()) {
            error(function.span, "B5003",
                  "IR deed '" + function.name + "' has no basic blocks");
            continue;
        }

        IrControlFlowGraph graph;
        std::unordered_map<std::string, const IrBlock*> block_names;
        for (const auto& block : function.blocks) {
            if (block.name.empty()) {
                error(block.span, "B5004", "IR basic block has no name");
            } else if (block_names.find(block.name) != block_names.end()) {
                error(block.span, "B5005",
                      "duplicate IR block name '" + block.name + "'");
            } else {
                block_names[block.name] = &block;
            }
        }

        std::unordered_map<std::size_t, BType> register_types;
        std::unordered_map<std::string, BType> local_types;
        for (const auto& parameter : function.parameters) {
            local_types[parameter.first] = parameter.second;
        }
        std::unordered_set<std::size_t> register_ids;

        auto same_type = [](const BType& left, const BType& right) {
            if (left.kind == TypeKind::Unknown ||
                right.kind == TypeKind::Unknown) return true;
            if (left.kind != right.kind) return false;
            if (left.kind == TypeKind::Array ||
                left.kind == TypeKind::Optional ||
                left.kind == TypeKind::Function ||
                left.kind == TypeKind::Kind) {
                if (left.arguments.size() != right.arguments.size()) return false;
                for (std::size_t i = 0; i < left.arguments.size(); ++i) {
                    if (left.arguments[i].kind != TypeKind::Unknown &&
                        right.arguments[i].kind != TypeKind::Unknown) {
                        if (left.arguments[i].kind != right.arguments[i].kind) {
                            return false;
                        }
                        if (left.arguments[i].name != right.arguments[i].name &&
                            left.arguments[i].kind != TypeKind::Array &&
                            left.arguments[i].kind != TypeKind::Optional &&
                            left.arguments[i].kind != TypeKind::Function &&
                            left.arguments[i].kind != TypeKind::Kind) {
                            return false;
                        }
                    }
                }
                return true;
            }
            return left.name == right.name;
        };

        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                if (instruction.result.kind == IrValueKind::Register) {
                    if (register_ids.find(instruction.result.id) != register_ids.end()) {
                        error(instruction.span, "B5015",
                              "duplicate IR register definition thread.value%" +
                              std::to_string(instruction.result.id));
                    } else {
                        register_ids.insert(instruction.result.id);
                        register_types[instruction.result.id] = instruction.result.type;
                    }
                } else if (instruction.result.kind == IrValueKind::Local) {
                    auto found = local_types.find(instruction.result.text);
                    if (instruction.opcode == IrOpcode::LocalPut &&
                        instruction.operands.size() == 1 &&
                        found == local_types.end()) {
                        local_types[instruction.result.text] =
                            instruction.operands[0].type;
                    }
                }
            }
        }

        for (const auto& block : function.blocks) {
            for (std::size_t i = 0; i < block.instructions.size(); ++i) {
                const IrInstruction& instruction = block.instructions[i];
                bool is_terminator =
                    instruction.opcode == IrOpcode::Jump ||
                    instruction.opcode == IrOpcode::BranchTest ||
                    instruction.opcode == IrOpcode::YieldResult ||
                    instruction.opcode == IrOpcode::ReturnVoid ||
                    instruction.opcode == IrOpcode::ThrowMark;
                if (is_terminator && i + 1 != block.instructions.size()) {
                    error(instruction.span, "B5013",
                          "terminator is not the final instruction in block '" +
                          block.name + "'");
                }

                switch (instruction.opcode) {
                    case IrOpcode::MarkConst:
                        if (instruction.operands.size() != 1 ||
                            instruction.operands[0].kind != IrValueKind::Constant ||
                            instruction.result.kind != IrValueKind::Register) {
                            error(instruction.span, "B5022",
                                  "invalid mark.const instruction");
                        } else if (!same_type(instruction.result.type,
                                              instruction.operands[0].type)) {
                            error(instruction.span, "B5016",
                                  "mark.const register type mismatch");
                        }
                        break;
                    case IrOpcode::CopyValue:
                        if (instruction.operands.size() != 1 ||
                            instruction.result.kind != IrValueKind::Register) {
                            error(instruction.span, "B5022",
                                  "invalid copy.value instruction");
                        } else if (!same_type(instruction.result.type,
                                              instruction.operands[0].type)) {
                            error(instruction.span, "B5016",
                                  "copy.value result type mismatch");
                        }
                        break;
                    case IrOpcode::Arithmetic:
                        if (instruction.operands.empty() ||
                            instruction.result.kind != IrValueKind::Register) {
                            error(instruction.span, "B5022",
                                  "invalid arith.calc instruction");
                        } else if (instruction.operands.size() == 2 &&
                                   !same_type(instruction.operands[0].type,
                                              instruction.operands[1].type)) {
                            error(instruction.span, "B5016",
                                  "arithmetic operand types differ");
                        }
                        break;
                    case IrOpcode::Compare:
                        if (instruction.operands.size() != 2 ||
                            instruction.result.kind != IrValueKind::Register ||
                            instruction.result.type.kind != TypeKind::Boolean) {
                            error(instruction.span, "B5026",
                                  "invalid compare.test instruction");
                        } else if (!same_type(instruction.operands[0].type,
                                              instruction.operands[1].type)) {
                            error(instruction.span, "B5026",
                                  "comparison operand types differ");
                        }
                        break;
                    case IrOpcode::LocalPut:
                        if (instruction.operands.size() != 1 ||
                            instruction.result.kind != IrValueKind::Local) {
                            error(instruction.span, "B5022",
                                  "invalid thread.put instruction");
                        } else {
                            auto found = local_types.find(instruction.result.text);
                            if (found == local_types.end()) {
                                error(instruction.span, "B5017",
                                      "undefined local slot '" +
                                      instruction.result.text + "'");
                            } else if (!same_type(found->second,
                                                   instruction.operands[0].type)) {
                                error(instruction.span, "B5018",
                                      "local slot '" +
                                      instruction.result.text +
                                      "' has incompatible type");
                            }
                        }
                        break;
                    case IrOpcode::LocalGet:
                        if (instruction.operands.size() != 1 ||
                            instruction.operands[0].kind != IrValueKind::Local ||
                            instruction.result.kind != IrValueKind::Register) {
                            error(instruction.span, "B5022",
                                  "invalid thread.get instruction");
                        } else {
                            auto found = local_types.find(instruction.operands[0].text);
                            if (found == local_types.end()) {
                                error(instruction.span, "B5017",
                                      "undefined local slot '" +
                                      instruction.operands[0].text + "'");
                            } else if (!same_type(found->second,
                                                   instruction.result.type)) {
                                error(instruction.span, "B5018",
                                      "thread.get result type mismatch for '" +
                                      instruction.operands[0].text + "'");
                            }
                        }
                        break;
                    case IrOpcode::ArrayMake:
                        if (instruction.result.kind != IrValueKind::Register ||
                            instruction.result.type.kind != TypeKind::Array) {
                            error(instruction.span, "B5027",
                                  "invalid array.weave result");
                        } else {
                            for (const auto& item : instruction.operands) {
                                if (instruction.result.type.arguments.empty() ||
                                    !same_type(instruction.result.type.arguments[0],
                                               item.type)) {
                                    error(instruction.span, "B5027",
                                          "array.weave element type mismatch");
                                    break;
                                }
                            }
                        }
                        break;
                    case IrOpcode::ArrayGet:
                        if (instruction.operands.size() != 2 ||
                            instruction.result.kind != IrValueKind::Register ||
                            instruction.operands[0].kind != IrValueKind::Register ||
                            instruction.operands[0].type.kind != TypeKind::Array ||
                            instruction.operands[1].type.kind != TypeKind::Integer ||
                            instruction.operands[0].type.arguments.empty()) {
                            error(instruction.span, "B5027",
                                  "invalid array.fetch instruction");
                        } else if (!same_type(instruction.result.type,
                                              instruction.operands[0].type.arguments[0])) {
                            error(instruction.span, "B5027",
                                  "array.fetch result type mismatch");
                        }
                        break;
                    case IrOpcode::ArraySet:
                        if (instruction.operands.size() != 3 ||
                            instruction.operands[0].type.kind != TypeKind::Array ||
                            instruction.operands[1].type.kind != TypeKind::Integer ||
                            instruction.operands[0].type.arguments.empty()) {
                            error(instruction.span, "B5027",
                                  "invalid array.place instruction");
                        } else if (!same_type(
                                       instruction.operands[0].type.arguments[0],
                                       instruction.operands[2].type)) {
                            error(instruction.span, "B5027",
                                  "array.place value type mismatch");
                        }
                        break;
                    case IrOpcode::DeedCall: {
                        if (instruction.operation.rfind(
                                "@record_make:", 0) == 0) {
                            const std::string descriptor =
                                instruction.operation.substr(13);
                            const std::size_t separator =
                                descriptor.find('|');
                            const std::string record_name =
                                descriptor.substr(0, separator);
                            std::size_t field_count = 0;
                            std::size_t position = separator;
                            while (position != std::string::npos) {
                                ++field_count;
                                position = descriptor.find('|', position + 1);
                            }
                            if (record_name.empty() ||
                                instruction.result.type.kind != TypeKind::Record ||
                                instruction.result.type.name != record_name ||
                                instruction.operands.size() != field_count) {
                                error(instruction.span, "B5019",
                                      "invalid record construction call");
                            }
                            break;
                        }
                        std::string native_name = instruction.operation;
                        if (native_name == "@show") native_name = "show";
                        if (native_name == "@record_get") {
                            native_name = "record_get";
                        }
                        if (native_name == "@map_get") {
                            native_name = "map_get";
                        }
                        auto native_id = runtime_native_id(native_name);
                        if (native_id) {
                            const auto arity = runtime_native_arity(*native_id);
                            if (instruction.operands.size() < arity.first ||
                                instruction.operands.size() > arity.second) {
                                error(instruction.span, "B5019",
                                      "native '" + native_name + "' expects " +
                                      std::to_string(arity.first) +
                                      (arity.first == arity.second
                                           ? " arguments"
                                           : " or more arguments") +
                                      ", got " +
                                      std::to_string(instruction.operands.size()));
                                break;
                            }
                            BType expected(TypeKind::Unknown, "Unknown", {});
                            switch (*native_id) {
                                case RuntimeNativeId::TextLength:
                                case RuntimeNativeId::TextFind:
                                case RuntimeNativeId::ArraySize:
                                case RuntimeNativeId::CollectionLength:
                                    expected = BType::primitive("Integer");
                                    break;
                                case RuntimeNativeId::TextSlice:
                                    expected = BType::primitive("String");
                                    break;
                                case RuntimeNativeId::MapContains:
                                case RuntimeNativeId::MapRemove:
                                case RuntimeNativeId::SetContains:
                                case RuntimeNativeId::SetRemove:
                                case RuntimeNativeId::ArrayContains:
                                    expected = BType::primitive("Boolean");
                                    break;
                                case RuntimeNativeId::ArrayIndexOf:
                                    expected = BType::primitive("Integer");
                                    break;
                                case RuntimeNativeId::MapNew:
                                    expected = BType::kind_type("Map");
                                    expected.arguments = {
                                        BType(TypeKind::Unknown, "Unknown", {}),
                                        BType(TypeKind::Unknown, "Unknown", {})
                                    };
                                    break;
                                case RuntimeNativeId::SetNew:
                                    expected = BType::kind_type("Set");
                                    expected.arguments = {
                                        BType(TypeKind::Unknown, "Unknown", {})
                                    };
                                    break;
                                case RuntimeNativeId::MapKeys:
                                case RuntimeNativeId::SetItems:
                                    if (!instruction.operands.empty() &&
                                        !instruction.operands[0].type.arguments.empty()) {
                                        expected = BType::array(
                                            instruction.operands[0].type.arguments[0]);
                                    }
                                    break;
                                case RuntimeNativeId::MapGet:
                                    if (!instruction.operands.empty() &&
                                        instruction.operands[0].type.arguments.size() == 2) {
                                        expected =
                                            instruction.operands[0].type.arguments[1];
                                    }
                                    break;
                                case RuntimeNativeId::CollectionAt:
                                    if (!instruction.operands.empty() &&
                                        !instruction.operands[0].type.arguments.empty()) {
                                        expected =
                                            instruction.operands[0].type.arguments[0];
                                    }
                                    break;
                                case RuntimeNativeId::ArraySet:
                                case RuntimeNativeId::ArrayPush:
                                case RuntimeNativeId::MapSet:
                                case RuntimeNativeId::SetAdd:
                                case RuntimeNativeId::Show:
                                case RuntimeNativeId::RecordMake:
                                    expected = BType::primitive("Void");
                                    break;
                                case RuntimeNativeId::ArrayRemove:
                                    if (!instruction.operands.empty() &&
                                        !instruction.operands[0].type.arguments.empty()) {
                                        expected =
                                            instruction.operands[0].type.arguments[0];
                                    }
                                    break;
                                case RuntimeNativeId::ArrayCopy:
                                case RuntimeNativeId::MapCopy:
                                case RuntimeNativeId::SetCopy:
                                    if (!instruction.operands.empty()) {
                                        expected = instruction.operands[0].type;
                                    }
                                    break;
                                case RuntimeNativeId::RecordGet:
                                    break;
                            }
                            if (!same_type(expected, instruction.result.type)) {
                                error(instruction.span, "B5021",
                                      "native call result type mismatch");
                            }
                            if (*native_id == RuntimeNativeId::RecordGet &&
                                (instruction.operands.size() != 2 ||
                                 instruction.operands[0].type.kind != TypeKind::Record ||
                                 instruction.operands[1].kind != IrValueKind::Constant ||
                                 instruction.operands[1].type.name != "String")) {
                                error(instruction.span, "B5019",
                                      "invalid record field access call");
                            }
                            break;
                        }
                        auto found = signatures.find(instruction.operation);
                        if (found == signatures.end()) {
                            error(instruction.span, "B5019",
                                  "invalid call to unknown deed '" +
                                  instruction.operation + "'");
                        } else {
                            const IrFunction& target = *found->second;
                            if (instruction.operands.size() !=
                                target.parameters.size()) {
                                error(instruction.span, "B5019",
                                      "deed '" + target.name + "' expects " +
                                      std::to_string(target.parameters.size()) +
                                      " arguments, got " +
                                      std::to_string(instruction.operands.size()));
                            }
                            std::size_t count =
                                instruction.operands.size() < target.parameters.size()
                                    ? instruction.operands.size()
                                    : target.parameters.size();
                            for (std::size_t a = 0; a < count; ++a) {
                                if (!same_type(target.parameters[a].second,
                                                instruction.operands[a].type)) {
                                    error(instruction.span, "B5020",
                                          "argument " + std::to_string(a + 1) +
                                          " to deed '" + target.name +
                                          "' has incompatible type");
                                }
                            }
                            if (!same_type(target.result_type,
                                            instruction.result.type)) {
                                error(instruction.span, "B5021",
                                      "deed call result type mismatch");
                            }
                        }
                        break;
                    }
                    case IrOpcode::BranchTest:
                        if (instruction.operands.size() != 3 ||
                            instruction.operands[1].kind != IrValueKind::Constant ||
                            instruction.operands[2].kind != IrValueKind::Constant) {
                            error(instruction.span, "B5024",
                                  "invalid branch.test instruction");
                        } else if (instruction.operation == "when" ||
                                   instruction.operation == "while") {
                            if (instruction.operands[0].type.kind !=
                                TypeKind::Boolean) {
                                error(instruction.span, "B5024",
                                      "Boolean branch condition required");
                            }
                        } else if (instruction.operation == "repeat" &&
                                   instruction.operands[0].type.kind !=
                                   TypeKind::Integer) {
                            error(instruction.span, "B5024",
                                  "repeat branch condition must be Integer");
                        }
                        break;
                    case IrOpcode::Jump:
                        if (instruction.operands.size() != 1 ||
                            instruction.operands[0].kind != IrValueKind::Constant) {
                            error(instruction.span, "B5024",
                                  "invalid band.jump instruction");
                        }
                        break;
                    case IrOpcode::YieldResult:
                        if (instruction.operands.size() != 1 ||
                            instruction.result.kind != IrValueKind::Register ||
                            !same_type(function.result_type,
                                       instruction.operands[0].type)) {
                            error(instruction.span, "B5021",
                                  "deed.yield return type mismatch");
                        }
                        break;
                    case IrOpcode::ReturnVoid:
                        if (!instruction.operands.empty() ||
                            function.result_type.kind != TypeKind::Void) {
                            error(instruction.span, "B5021",
                                  "deed.finish is invalid for this result type");
                        }
                        break;
                    case IrOpcode::Label:
                        if (instruction.operands.empty()) {
                            error(instruction.span, "B5022",
                                  "invalid band.label instruction");
                        }
                        break;
                    case IrOpcode::ThrowMark:
                        break;
                }

                for (const auto& operand : instruction.operands) {
                    if (operand.kind == IrValueKind::Register &&
                        register_ids.find(operand.id) == register_ids.end()) {
                        error(instruction.span, "B5014",
                              "undefined IR register thread.value%" +
                              std::to_string(operand.id));
                    }
                    if (operand.kind == IrValueKind::Register) {
                        auto defined = register_types.find(operand.id);
                        if (defined != register_types.end() &&
                            !same_type(defined->second, operand.type)) {
                            error(instruction.span, "B5016",
                                  "register operand type mismatch for thread.value%" +
                                  std::to_string(operand.id));
                        }
                    }
                }
            }
        }

        for (const auto& block : function.blocks) {
            if (block.instructions.empty()) {
                error(block.span, "B5013",
                      "block '" + block.name +
                      "' has no terminator");
                continue;
            }
            const IrOpcode last = block.instructions.back().opcode;
            if (last != IrOpcode::Jump &&
                last != IrOpcode::BranchTest &&
                last != IrOpcode::YieldResult &&
                last != IrOpcode::ReturnVoid &&
                last != IrOpcode::ThrowMark) {
                error(block.span, "B5013",
                      "block '" + block.name +
                      "' is not terminated");
            }
        }

        for (const auto& block : function.blocks) {
            graph.successors[block.name] = {};
            graph.predecessors[block.name] = {};
        }
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                if (instruction.opcode == IrOpcode::Jump ||
                    instruction.opcode == IrOpcode::BranchTest) {
                    std::size_t target_start =
                        instruction.opcode == IrOpcode::Jump ? 0 : 1;
                    for (std::size_t i = target_start;
                         i < instruction.operands.size(); ++i) {
                        const IrValue& target = instruction.operands[i];
                        if (target.kind == IrValueKind::Constant) {
                            if (block_names.find(target.text) == block_names.end()) {
                                error(instruction.span, "B5006",
                                      "IR branch targets missing block '" +
                                      target.text + "'");
                            } else {
                                graph.successors[block.name].push_back(target.text);
                                graph.predecessors[target.text].push_back(block.name);
                            }
                        }
                    }
                }
            }
        }

        std::unordered_map<std::string, bool> visited;
        if (!function.blocks.empty()) {
            std::vector<std::string> work;
            work.push_back(function.blocks.front().name);
            visited[function.blocks.front().name] = true;
            while (!work.empty()) {
                std::string name = work.back();
                work.pop_back();
                graph.reachable[name] = true;
                for (const std::string& successor : graph.successors[name]) {
                    if (!visited[successor]) {
                        visited[successor] = true;
                        work.push_back(successor);
                    }
                }
            }
        }
        for (const auto& block : function.blocks) {
            if (!visited[block.name]) {
                error(block.span, "B5023",
                      "unreachable IR block '" + block.name + "'");
            }
        }
    }
    return diagnostics;
}

} // namespace bhasa
