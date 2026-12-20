#pragma once

#include "lexer.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sisl {

enum class Stage { Vertex, Fragment };
enum class ExpressionKind { Name, Number, Call, Member, Unary, Binary, Index, Conditional };

/// The token names the operator, callee, member or leaf. Children follow source order.
struct Expression {
    ExpressionKind kind;
    Token token;
    std::vector<Expression> children;
};

enum class StatementKind {
    Input,
    Output,
    Uniform,
    Local,
    Assignment,
    Record,
    Field,
    Storage,
    Function,
    Parameter,
    If,
    For,
    While,
    Return,
    Break,
    Continue,
    Discard,
    Call,
    Depth
};

/// Blocks own their children. Parameters, array initializers and for-loop clauses
/// are kept separate from the executable body. Extent zero denotes a non-array.
struct Statement {
    StatementKind kind;
    Token name;
    std::optional<Token> type;
    std::optional<Expression> value;
    std::optional<Expression> target;
    std::string op;
    unsigned extent = 0;
    unsigned binding = 0;
    std::vector<Statement> parameters;
    std::vector<Statement> body;
    std::vector<Statement> alternative;
    std::vector<Expression> elements;
};

/// An owned syntax tree for one stage, independent of the source buffer.
struct Shader {
    Stage stage;
    Token entry;
    std::vector<Statement> statements;
};

/// Parses one complete source file. Throws std::runtime_error on lexical or syntax errors.
Shader parse(std::string_view source);

} // namespace sisl
