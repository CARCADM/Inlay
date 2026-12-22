#include "semantic.hpp"

#include "lexer.hpp"
#include "private/types.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sisl {
namespace {

using namespace detail;
using Kind = StatementKind;
using Expr = ExpressionKind;

std::string location(const Token& token)
{
    return std::to_string(token.line) + ":" + std::to_string(token.column);
}

bool portableStorageField(const Type& type)
{
    // These types have the same stride in std430 and HLSL StructuredBuffer.
    return type == "vec4" || type == "ivec4" || type == "uvec4" || type == "mat4";
}

Type literalType(const Token& token)
{
    const auto& text = token.text;
    if (text.back() != 'i' && text.back() != 'u') return "float";
    const auto end = text.data() + text.size() - 1;
    unsigned value = 0;
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || (text.back() == 'i' && value > 2147483647u)) {
        syntaxError(token, "invalid or out-of-range integer literal");
    }
    return text.back() == 'i' ? "int" : "uint";
}

struct Symbol {
    Type type;
    Kind kind;
    Token name;
    bool initialized;
    bool writable;
    unsigned extent;
};

class Validator {
public:
    explicit Validator(Analysis* inferred = nullptr) : inferred_(inferred) {}

    void check(const Shader& shader)
    {
        stage_ = shader.stage;
        const bool terminated = block(shader.statements, true);
        bool hasOutput = false;
        for (const auto& item : shader.statements) {
            if (item.kind == Kind::Output) {
                hasOutput = true;
                if (!terminated && !symbols_.at(item.name.text).initialized) {
                    syntaxError(item.name,
                                "output '" + item.name.text + "' is never assigned on at least one path");
                }
            }
        }
        if (!hasOutput && !depth_) syntaxError(shader.entry, "stage must declare at least one output");
        if (hasOutput && depth_) syntaxError(shader.entry, "depth stage cannot have color outputs");
    }

private:
    using Scope = std::map<std::string, Symbol>;

    void available(const Token& name) const
    {
        const auto found = symbols_.find(name.text);
        if (found != symbols_.end()) {
            syntaxError(name, "duplicate declaration of '" + name.text + "' (first declared at " +
                                  location(found->second.name) + ")");
        }
        if (isTypeName(name.text) || records_.count(name.text) || functions_.count(name.text) ||
            name.text == "true" || name.text == "false" || name.text == "void") {
            syntaxError(name, "reserved type name or duplicate declaration '" + name.text + "'");
        }
    }

    Type declared(const Statement& item) const
    {
        const auto& type = item.type->text;
        if (!isTypeName(type) && !records_.count(type))
            syntaxError(*item.type, "unknown type '" + type + "'");
        if (isResource(type) && (stage_ != Stage::Fragment || item.kind != Kind::Uniform)) {
            syntaxError(item.name, type + " requires a fragment uniform declaration");
        }
        if (item.extent && (item.kind != Kind::Uniform || isResource(type))) {
            syntaxError(item.name, "fixed arrays require a value uniform or initialized let");
        }
        return type;
    }

    void record(const Statement& item)
    {
        available(item.name);
        if (isIntrinsic(item.name.text) || item.body.empty())
            syntaxError(item.name, "invalid or empty structure");
        std::set<std::string> fields;
        for (const auto& field : item.body) {
            declared(field);
            if (!fields.insert(field.name.text).second)
                syntaxError(field.name, "duplicate structure member");
        }
        records_.emplace(item.name.text, &item);
    }

    void function(const Statement& item)
    {
        available(item.name);
        if (isIntrinsic(item.name.text) || item.extent)
            syntaxError(item.name, "invalid function declaration");
        returnType_ = item.type->text == "void" ? "void" : declared(item);
        auto outer = symbols_;
        for (auto it = symbols_.begin(); it != symbols_.end();) {
            if (it->second.kind == Kind::Uniform || it->second.kind == Kind::Storage)
                ++it;
            else
                it = symbols_.erase(it);
        }
        for (const auto& param : item.parameters)
            declare(param);
        if (!block(item.body) && returnType_ != "void") {
            syntaxError(item.name, "function must return a value on all paths");
        }
        returnType_.clear();
        symbols_ = std::move(outer);
        functions_.emplace(item.name.text, &item);
    }

    void declare(const Statement& item)
    {
        const auto& name = item.name;
        available(name);
        Type type;
        if (item.kind == Kind::Local) {
            if (item.extent) {
                if (item.elements.size() != item.extent)
                    syntaxError(name, "array initializer size mismatch");
                for (const auto& element : item.elements) {
                    const auto next = infer(element);
                    if (!type.empty() && type != next)
                        syntaxError(element.token, "array element type mismatch");
                    type = next;
                }
            } else {
                type = infer(*item.value);
            }
        } else {
            type = declared(item);
            if (item.kind == Kind::Input || item.kind == Kind::Output) {
                if (scalar(type) != "float" && !isInteger(scalar(type))) {
                    syntaxError(name, "stage interfaces require numeric types");
                }
            }
            if (item.kind == Kind::Storage) {
                if (!slots_.insert(item.binding).second) syntaxError(name, "duplicate storage binding");
                if (!portableStorageField(type)) {
                    if (!records_.count(type)) syntaxError(name, "unsupported storage element type");
                    for (const auto& field : records_.at(type)->body) {
                        if (!portableStorageField(field.type->text)) {
                            syntaxError(field.name,
                                        "portable storage requires vec4, ivec4, uvec4 or mat4 fields");
                        }
                    }
                }
            }
        }
        const bool writable = item.kind == Kind::Local || item.kind == Kind::Output ||
                              (item.kind == Kind::Parameter && item.op == "inout");
        symbols_.emplace(name.text,
                         Symbol{type, item.kind, name, item.kind != Kind::Output, writable, item.extent});
    }

    // A terminating branch contributes no state to subsequent statements.
    bool branch(const Statement& item)
    {
        if (infer(*item.value) != "bool") syntaxError(item.name, "condition must be bool");
        auto outer = symbols_;
        const bool leftEnds = block(item.body);
        auto left = std::move(symbols_);
        symbols_ = outer;
        const bool rightEnds = block(item.alternative);
        for (auto& [name, symbol] : outer) {
            symbol.initialized =
                (leftEnds || left.at(name).initialized) && (rightEnds || symbols_.at(name).initialized);
        }
        symbols_ = std::move(outer);
        return leftEnds && rightEnds;
    }

    bool block(const std::vector<Statement>& items, bool top = false)
    {
        bool ends = false;
        for (const auto& item : items) {
            if (ends) syntaxError(item.name, "unreachable statement");
            switch (item.kind) {
                case Kind::Record:
                case Kind::Function:
                case Kind::Input:
                case Kind::Output:
                case Kind::Uniform:
                case Kind::Storage:
                case Kind::Depth:
                    if (!top) syntaxError(item.name, "declaration requires stage scope");
                    if (item.kind == Kind::Record)
                        record(item);
                    else if (item.kind == Kind::Function)
                        function(item);
                    else if (item.kind == Kind::Depth) {
                        if (stage_ != Stage::Fragment || depth_)
                            syntaxError(item.name, "invalid depth declaration");
                        depth_ = true;
                    } else
                        declare(item);
                    break;
                case Kind::Local:
                    declare(item);
                    break;
                case Kind::Assignment:
                    assign(item);
                    break;
                case Kind::Call:
                    infer(*item.value, true);
                    break;
                case Kind::If:
                    ends = branch(item);
                    break;
                case Kind::For:
                case Kind::While: {
                    auto outer = symbols_;
                    if (item.kind == Kind::For) {
                        if (item.parameters[0].extent || item.parameters[1].kind != Kind::Assignment) {
                            syntaxError(item.name, "for requires a local counter and update");
                        }
                        declare(item.parameters[0]);
                        if (item.parameters[1].name.text != item.parameters[0].name.text) {
                            syntaxError(item.name, "for update must target its counter");
                        }
                        assign(item.parameters[1]);
                    }
                    if (infer(*item.value) != "bool") syntaxError(item.name, "condition must be bool");
                    ++loops_;
                    block(item.body);
                    --loops_;
                    symbols_ = std::move(outer);
                    break;
                }
                case Kind::Return:
                    if (returnType_.empty()) syntaxError(item.name, "return requires a function");
                    if ((item.value ? infer(*item.value) : "void") != returnType_) {
                        syntaxError(item.name, "expected return type " + returnType_);
                    }
                    ends = true;
                    break;
                case Kind::Continue:
                case Kind::Break:
                    if (!loops_) syntaxError(item.name, "loop control outside loop");
                    ends = true;
                    break;
                case Kind::Discard:
                    if (stage_ != Stage::Fragment)
                        syntaxError(item.name, "discard requires a fragment stage");
                    ends = true;
                    break;
                default:
                    syntaxError(item.name, "invalid statement");
            }
        }
        return ends;
    }

    Symbol& lookup(const Token& name)
    {
        auto found = symbols_.find(name.text);
        if (found == symbols_.end()) syntaxError(name, "undeclared name '" + name.text + "'");
        return found->second;
    }

    Symbol& resolve(const Expression& node)
    {
        auto& symbol = lookup(node.token);
        if (inferred_ && (symbol.kind == Kind::Local || symbol.kind == Kind::Parameter)) {
            inferred_->locals.insert(&node);
        }
        return symbol;
    }

    Symbol& writable(const Expression& node)
    {
        if (node.kind == Expr::Name) {
            auto& target = resolve(node);
            if (!target.writable)
                syntaxError(node.token, "cannot assign to read-only '" + node.token.text + "'");
            return target;
        }
        if (node.kind != Expr::Member && node.kind != Expr::Index)
            syntaxError(node.token, "expected writable target");
        auto& target = writable(node.children[0]);
        if (node.kind == Expr::Member && isVector(infer(node.children[0]))) {
            const auto& mask = node.token.text;
            if (std::set<char>(mask.begin(), mask.end()).size() != mask.size()) {
                syntaxError(node.token, "duplicate component in writable swizzle");
            }
        }
        if (node.kind == Expr::Index && node.children[0].kind != Expr::Name &&
            isMatrix(infer(node.children[0])))
            syntaxError(node.token, "matrix columns are read-only");
        if (node.kind == Expr::Index && node.children[0].kind == Expr::Name && !target.extent &&
            isMatrix(target.type))
            syntaxError(node.token, "matrix columns are read-only");
        return target;
    }

    void assign(const Statement& item)
    {
        auto& symbol = writable(*item.target);
        const bool whole = item.target->kind == Expr::Name && item.op == "=";
        const auto type = whole ? symbol.type : infer(*item.target);
        if (whole && symbol.extent) syntaxError(item.name, "assign individual array elements");
        if (!item.value) {
            if (!isInteger(type) && type != "float")
                syntaxError(item.name, "increment requires numeric scalar");
        } else {
            auto result = infer(*item.value);
            if (!whole && item.op != "=") {
                auto op = item.name;
                op.text = item.op.substr(0, 1);
                result = binaryType(op, type, result);
            }
            if (result != type) {
                syntaxError(item.name,
                            "cannot assign " + result + " to '" + item.name.text + "' of type " + type);
            }
        }
        symbol.initialized = true;
    }

    Type infer(const Expression& expression, bool allowVoid = false)
    {
        const auto type = expressionType(expression);
        if (type == "void" && !allowVoid) syntaxError(expression.token, "void call has no value");
        if (inferred_) inferred_->types.emplace(&expression, type);
        return type;
    }

    Type textureCall(const Expression& node)
    {
        const auto& args = node.children;
        const auto& name = node.token.text;
        if (stage_ != Stage::Fragment)
            syntaxError(node.token, name + " is only available in fragment shaders");
        const bool fetch = name == "texelFetch";
        if (args.size() != (fetch ? 4 : 3))
            syntaxError(node.token, name + " expects image, sampler and coordinates or mip");
        if (args[0].kind != Expr::Name || !isResource(lookup(args[0].token).type) ||
            lookup(args[0].token).type == "sampler") {
            syntaxError(args[0].token,
                        name + " requires a texture2D uniform, textureCube or texture2DArray");
        }
        if (args[1].kind != Expr::Name || lookup(args[1].token).type != "sampler") {
            syntaxError(args[1].token, name + " requires a sampler uniform");
        }
        const auto& image = lookup(args[0].token).type;
        const auto coord = infer(args[2]);
        if (name == "textureSize") {
            if (coord != "int") syntaxError(node.token, "textureSize mip must be int");
            return image == "texture2DArray" ? "ivec3" : "ivec2";
        }
        if (fetch && (image == "textureCube" || infer(args[3]) != "int")) {
            syntaxError(node.token, "texelFetch requires 2D or array texture and int mip");
        }
        const Type expected = std::string(fetch ? "ivec" : "vec") + (image == "texture2D" ? "2" : "3");
        if (coord != expected)
            syntaxError(args[2].token, name + " expects " + expected + " coordinates, got " + coord);
        return "vec4";
    }

    Type call(const Expression& node)
    {
        const auto& name = node.token.text;
        if (name == "sample" || name == "textureSize" || name == "texelFetch") return textureCall(node);
        std::vector<Type> arguments;
        for (const auto& child : node.children)
            arguments.push_back(infer(child));
        const bool record = records_.count(name) != 0;
        if (!record && !functions_.count(name)) return callType(node.token, arguments, stage_);
        const auto& params = record ? records_.at(name)->body : functions_.at(name)->parameters;
        if (arguments.size() != params.size())
            syntaxError(node.token, "wrong argument count for " + name);
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (params[i].type->text != arguments[i]) {
                syntaxError(node.children[i].token, name + " argument " + std::to_string(i + 1) +
                                                        " expects " + params[i].type->text + ", got " +
                                                        arguments[i]);
            }
            if (params[i].op == "inout") writable(node.children[i]);
        }
        return record ? name : functions_.at(name)->type->text;
    }

    Type member(const Token& token, const Type& base)
    {
        const auto& text = token.text;
        if (records_.count(base)) {
            for (const auto& field : records_.at(base)->body) {
                if (field.name.text == text) return field.type->text;
            }
            syntaxError(token, base + " has no member '" + text + "'");
        }
        if (isVector(base) && text.size() <= 4) {
            for (std::string_view alphabet : {"xyzw", "rgba", "stpq"}) {
                if (text.find_first_not_of(alphabet.substr(0, width(base))) == std::string::npos) {
                    return text.size() == 1
                               ? scalar(base)
                               : base.substr(0, base.size() - 1) + std::to_string(text.size());
                }
            }
        }
        syntaxError(token, "invalid swizzle '." + text + "' on " + base);
    }

    Type index(const Expression& node)
    {
        const auto& base = node.children[0];
        const auto& offset = node.children[1];
        if (!isInteger(infer(offset))) syntaxError(offset.token, "index must be int or uint");
        // infer() has already checked the integer literal's spelling and range.
        // Unsized storage has no static upper bound, but a negative index is
        // invalid there too. Unary signs can also wrap fixed-size indices.
        const Expression* literal = &offset;
        bool negative = false;
        while (literal->kind == Expr::Unary) {
            if (literal->token.text == "-") negative = !negative;
            literal = &literal->children.front();
        }
        const auto value = literal->kind == Expr::Number ? std::stoul(literal->token.text) : 0;
        if (negative && value != 0) syntaxError(offset.token, "index out of bounds");

        unsigned extent = 0;
        Type result;
        if (base.kind == Expr::Name) {
            const auto& symbol = resolve(base);
            if (symbol.kind == Kind::Storage) return symbol.type;
            extent = symbol.extent;
            result = symbol.type;
        }
        if (!extent) {
            const auto type = infer(base);
            if (!isVector(type) && !isMatrix(type)) syntaxError(node.token, "value cannot be indexed");
            extent = width(type);
            result = isMatrix(type) ? "vec" + std::to_string(extent) : scalar(type);
        }
        if (value >= extent) syntaxError(offset.token, "index out of bounds");
        return result;
    }

    Type expressionType(const Expression& expression)
    {
        const auto& token = expression.token;
        const auto& args = expression.children;
        switch (expression.kind) {
            case Expr::Number:
                return literalType(token);
            case Expr::Name: {
                if (token.text == "true" || token.text == "false") return "bool";
                const auto& symbol = resolve(expression);
                if (isResource(symbol.type)) {
                    syntaxError(token, "resource '" + token.text +
                                           "' can only be used in sample, texelFetch or textureSize");
                }
                if (symbol.extent || symbol.kind == Kind::Storage)
                    syntaxError(token, "array requires an index");
                if (!symbol.initialized)
                    syntaxError(token, "output '" + token.text + "' read before assignment");
                return symbol.type;
            }
            case Expr::Unary: {
                const auto type = infer(args[0]);
                if (token.text == "!"
                        ? type != "bool"
                        : (scalar(type) != "float" && scalar(type) != "int" && scalar(type) != "uint")) {
                    syntaxError(token, "invalid unary operator for " + type);
                }
                return type;
            }
            case Expr::Conditional: {
                if (infer(args[0]) != "bool") syntaxError(token, "condition must be bool");
                const auto type = infer(args[1]);
                if (type != infer(args[2]) || !isTypeName(type) || isMatrix(type)) {
                    syntaxError(token, "ternary branches require matching scalar or vector types");
                }
                return type;
            }
            case Expr::Index:
                return index(expression);
            case Expr::Member:
                return member(token, infer(args[0]));
            case Expr::Binary: {
                const auto left = infer(args[0]);
                return binaryType(token, left, infer(args[1]));
            }
            case Expr::Call:
                return call(expression);
        }
        syntaxError(token, "invalid expression");
    }

    Stage stage_ = Stage::Vertex;
    Scope symbols_;
    std::map<Type, const Statement*> records_;
    std::map<std::string, const Statement*> functions_;
    std::set<unsigned> slots_;
    Type returnType_;
    unsigned loops_ = 0;
    bool depth_ = false;
    Analysis* inferred_;
};

} // namespace

detail::Analysis detail::analyze(const Shader& shader)
{
    Analysis inferred;
    Validator{&inferred}.check(shader);
    return inferred;
}

void validate(const Shader& shader)
{
    Validator{}.check(shader);
}

void validateInterfaces(const Shader& first, const std::string& firstPath, const Shader& second,
                        const std::string& secondPath)
{
    if (first.stage == second.stage) {
        throw std::runtime_error(secondPath + ":" + location(second.entry) +
                                 ": expected one vertex and one fragment stage (other file " + firstPath +
                                 ")");
    }
    const bool vertexFirst = first.stage == Stage::Vertex;
    const auto& vertex = vertexFirst ? first : second;
    const auto& fragment = vertexFirst ? second : first;
    const auto& vertexPath = vertexFirst ? firstPath : secondPath;
    const auto& fragmentPath = vertexFirst ? secondPath : firstPath;

    // Match named records structurally, including nested definitions. Types are
    // declared before use, so comparing each common definition once suffices.
    std::map<Type, const Statement*> records;
    std::map<unsigned, const Statement*> storage;
    for (const auto& item : vertex.statements) {
        if (item.kind == Kind::Record) records.emplace(item.name.text, &item);
        if (item.kind == Kind::Storage) storage.emplace(item.binding, &item);
    }
    for (const auto& item : fragment.statements) {
        if (item.kind == Kind::Record && records.count(item.name.text)) {
            const auto& fields = records.at(item.name.text)->body;
            if (fields.size() != item.body.size() ||
                !std::equal(fields.begin(), fields.end(), item.body.begin(),
                            [](const Statement& a, const Statement& b) {
                                return a.name.text == b.name.text && a.type->text == b.type->text;
                            })) {
                throw std::runtime_error(fragmentPath + ":" + location(item.name) +
                                         ": incompatible structure " + item.name.text);
            }
        }
        if (item.kind == Kind::Storage) {
            for (const auto& [binding, other] : storage) {
                if ((other->name.text == item.name.text || binding == item.binding) &&
                    (binding != item.binding || other->type->text != item.type->text)) {
                    throw std::runtime_error(fragmentPath + ":" + location(item.name) +
                                             ": incompatible storage binding " + item.name.text);
                }
            }
        }
    }

    std::map<std::string, const Statement*> outputs;
    std::map<std::string, const Statement*> uniforms;
    for (const auto& item : vertex.statements) {
        if (item.kind == StatementKind::Output) {
            outputs.emplace(item.name.text, &item);
        } else if (item.kind == StatementKind::Uniform) {
            uniforms.emplace(item.name.text, &item);
        }
    }

    for (const auto& item : fragment.statements) {
        const bool input = item.kind == StatementKind::Input;
        if (!input && item.kind != StatementKind::Uniform) {
            continue;
        }
        const auto& declarations = input ? outputs : uniforms;
        const auto& name = item.name.text;
        const auto found = declarations.find(name);
        const auto prefix = fragmentPath + ":" + location(item.name) + ": ";
        if (found == declarations.end()) {
            if (input) {
                throw std::runtime_error(prefix + "fragment input '" + name +
                                         "' has no matching vertex output in " + vertexPath);
            }
            continue;
        }
        const auto& other = *found->second;
        if (item.extent != other.extent) {
            throw std::runtime_error(prefix + "array size mismatch for " + name);
        }
        if (item.type->text != other.type->text) {
            throw std::runtime_error(prefix + (input ? "fragment input '" : "uniform '") + name +
                                     "' has type " + item.type->text + ", expected " + other.type->text +
                                     " from " + vertexPath + ":" + location(other.name));
        }
    }
}

} // namespace sisl
