#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace bhasa {

struct SourceSpan {
    std::size_t offset = 0;
    std::size_t line = 1;
    std::size_t column = 1;
    std::size_t length = 0;
};

struct AstNode {
    SourceSpan span;
    virtual ~AstNode() = default;
};

struct TypeNode : AstNode {
    std::string name;
    std::vector<std::unique_ptr<TypeNode>> arguments;
    bool optional = false;
};

struct Expression : AstNode {};

struct LiteralExpression : Expression {
    enum class Kind { Integer, Decimal, String, Character, Boolean, None };
    Kind kind;
    std::string text;
};

struct NameExpression : Expression {
    std::string name;
};

struct UnaryExpression : Expression {
    std::string op;
    std::unique_ptr<Expression> operand;
};

struct BinaryExpression : Expression {
    std::string op;
    std::unique_ptr<Expression> left;
    std::unique_ptr<Expression> right;
};

struct CallExpression : Expression {
    std::unique_ptr<Expression> callee;
    std::vector<std::unique_ptr<Expression>> arguments;
};

struct MemberExpression : Expression {
    std::unique_ptr<Expression> object;
    std::string member;
};

struct IndexExpression : Expression {
    std::unique_ptr<Expression> object;
    std::unique_ptr<Expression> index;
};

struct ArrayExpression : Expression {
    std::vector<std::unique_ptr<Expression>> elements;
};

struct Statement : AstNode {};

struct Band {
    SourceSpan span;
    std::vector<std::unique_ptr<Statement>> statements;
};

struct ExpressionStatement : Statement {
    std::unique_ptr<Expression> expression;
};

struct BindStatement : Statement {
    bool fixed = false;
    std::string name;
    std::unique_ptr<TypeNode> type;
    std::unique_ptr<Expression> value;
};

struct YieldStatement : Statement {
    std::unique_ptr<Expression> value;
};

struct ReturnStatement : Statement {
    std::unique_ptr<Expression> value;
};

struct ThrowStatement : Statement {
    std::unique_ptr<Expression> value;
};

struct ShowStatement : Statement {
    std::unique_ptr<Expression> value;
};

struct WhenStatement : Statement {
    std::unique_ptr<Expression> condition;
    std::unique_ptr<Band> then_band;
    std::unique_ptr<Band> otherwise_band;
};

struct RepeatStatement : Statement {
    std::unique_ptr<Expression> count;
    std::unique_ptr<Band> body;
};

struct WhileStatement : Statement {
    std::unique_ptr<Expression> condition;
    std::unique_ptr<Band> body;
};

struct ForStatement : Statement {
    std::string name;
    std::unique_ptr<Expression> collection;
    std::unique_ptr<Band> body;
};

struct AttemptStatement : Statement {
    std::unique_ptr<Band> attempt_band;
    std::string recovery_name;
    std::unique_ptr<Band> recovery_band;
    std::unique_ptr<Band> finally_band;
};

struct SpawnStatement : Statement {
    std::unique_ptr<Expression> task;
};

struct AwaitStatement : Statement {
    std::unique_ptr<Expression> task;
};

struct Parameter {
    SourceSpan span;
    std::string name;
    std::unique_ptr<TypeNode> type;
};

struct RecordField {
    SourceSpan span;
    std::string name;
    std::unique_ptr<TypeNode> type;
};

struct ImportDeclaration : AstNode {
    std::string module_name;
    std::vector<std::string> names;
};

struct BindDeclaration : AstNode {
    bool fixed = false;
    std::string name;
    std::unique_ptr<TypeNode> type;
    std::unique_ptr<Expression> value;
};

struct DeedDeclaration : AstNode {
    std::string name;
    std::vector<Parameter> parameters;
    std::unique_ptr<TypeNode> return_type;
    std::unique_ptr<Band> body;
};

struct EntryDeclaration : AstNode {
    std::unique_ptr<Band> body;
};

struct RecordDeclaration : AstNode {
    std::string name;
    std::vector<RecordField> fields;
};

struct KindDeclaration : AstNode {
    std::string name;
    std::vector<std::string> parameters;
};

struct ModuleDocument : AstNode {
    std::string module_name;
    std::vector<ImportDeclaration> imports;
    std::vector<std::unique_ptr<AstNode>> declarations;
};

} // namespace bhasa
