#include "private/types.hpp"

#include "lexer.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace sisl::detail {
namespace {

const std::set<Type> vectors{"vec2",  "vec3",  "vec4",  "bvec2", "bvec3", "bvec4",
                             "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4"};
const std::set<std::string> intrinsics{"sample",   "texelFetch",  "textureSize",   "frontFacing",
                                       "min",      "max",         "abs",           "clamp",
                                       "pow",      "mix",         "smoothstep",    "sign",
                                       "floor",    "sin",         "cos",           "sqrt",
                                       "exp",      "dFdx",        "dFdy",          "distance",
                                       "reflect",  "refract",     "any",           "all",
                                       "lessThan", "greaterThan", "lessThanEqual", "greaterThanEqual",
                                       "equal",    "notEqual",    "normalize",     "length",
                                       "dot",      "cross"};

Type construct(const Token& call, const std::vector<Type>& args)
{
    const auto& target = call.text;
    if (isResource(target)) syntaxError(call, target + " must be supplied as a uniform");
    if (args.size() == 1 && args.front() == target) return target;
    int components = 0;
    for (const auto& arg : args) {
        if (!isTypeName(arg) || isMatrix(arg) || isResource(arg)) {
            syntaxError(call, target + " cannot take " + arg + " as a component");
        }
        components += width(arg);
    }
    if (components == 1 && (!isMatrix(target) || args[0] == "float")) return target;
    const int required = width(target) * (isMatrix(target) ? width(target) : 1);
    if (components != required) {
        syntaxError(call, target + " expects " + std::to_string(required) + " components, got " +
                              std::to_string(components));
    }
    return target;
}

} // namespace

bool isIntrinsic(const std::string& name)
{
    return intrinsics.count(name) != 0;
}

bool isVector(const Type& type)
{
    return vectors.count(type) != 0;
}

bool isInteger(const Type& type)
{
    return type == "int" || type == "uint";
}

bool isTypeName(const Type& type)
{
    return isVector(type) || isMatrix(type) || isResource(type) || isInteger(type) || type == "float" ||
           type == "bool";
}

bool isMatrix(const Type& type)
{
    return type == "mat2" || type == "mat3" || type == "mat4";
}

bool isResource(const Type& type)
{
    return type == "texture2D" || type == "textureCube" || type == "texture2DArray" || type == "sampler";
}

int width(const Type& type)
{
    return isVector(type) || isMatrix(type) ? type.back() - '0' : 1;
}

Type scalar(const Type& type)
{
    if (isMatrix(type)) return "float";
    if (!isVector(type)) return type;
    if (type.front() == 'i') return "int";
    if (type.front() == 'u') return "uint";
    if (type.front() == 'b') return "bool";
    return "float";
}

Type binaryType(const Token& op, const Type& left, const Type& right)
{
    const auto& symbol = op.text;
    if (symbol == "&&" || symbol == "||") {
        if (left == "bool" && right == left) return left;
    } else if (symbol == "==" || symbol == "!=") {
        if (left == right && (left == "bool" || left == "float" || isInteger(left))) return "bool";
    } else if (symbol == "<" || symbol == ">" || symbol == "<=" || symbol == ">=") {
        if (left == right && (left == "float" || isInteger(left))) return "bool";
    } else if (isTypeName(left) && isTypeName(right) && scalar(left) == scalar(right) &&
               scalar(left) != "bool" && (symbol != "%" || isInteger(scalar(left)))) {
        if (left == right || width(right) == 1) return left;
        if (width(left) == 1) return right;
        if (symbol == "*" && width(left) == width(right) && isMatrix(left) != isMatrix(right)) {
            return isMatrix(left) ? right : left;
        }
    }
    syntaxError(op, "operator '" + symbol + "' cannot combine " + left + " and " + right);
}

Type callType(const Token& call, const std::vector<Type>& args, Stage stage)
{
    const auto& name = call.text;
    if (isTypeName(name)) return construct(call, args);
    if (!isIntrinsic(name)) syntaxError(call, "unknown function or constructor '" + name + "'");
    if ((name == "dFdx" || name == "dFdy" || name == "frontFacing") && stage != Stage::Fragment) {
        syntaxError(call, name + " is only available in fragment shaders");
    }
    if (name == "frontFacing" && args.empty()) return "bool";
    const auto count = args.size();
    const Type a = count ? args[0] : "";
    const bool floating = scalar(a) == "float" && !isMatrix(a);
    const bool numeric = floating || isInteger(scalar(a));
    const bool matching = count >= 2 && args[1] == a;
    if (name == "normalize" || name == "length") {
        if (count != 1 || !floating || !isVector(a)) syntaxError(call, name + " expects one vector");
        return name == "length" ? "float" : a;
    }
    if (name == "dot" || name == "distance" || name == "reflect") {
        if (count != 2 || !matching || !floating || !isVector(a)) {
            syntaxError(call, name + " expects two vectors of the same type");
        }
        return name == "reflect" ? a : "float";
    }
    if (name == "cross") {
        if (count == 2 && matching && a == "vec3") return a;
        syntaxError(call, "cross expects two vec3 arguments");
    }
    if (count == 1) {
        if ((name == "any" || name == "all") && isVector(a) && scalar(a) == "bool") return "bool";
        if ((name == "abs" || name == "sign") && (floating || scalar(a) == "int")) return a;
        if (floating && (name == "floor" || name == "sin" || name == "cos" || name == "sqrt" ||
                         name == "exp" || name == "dFdx" || name == "dFdy"))
            return a;
    }
    if (count == 2) {
        if ((name == "min" || name == "max") && numeric && (matching || args[1] == scalar(a))) return a;
        if (name == "pow" && matching && floating) return a;
        if (matching && isVector(a) &&
            (name == "equal" || name == "notEqual" ||
             (numeric && (name == "lessThan" || name == "greaterThan" || name == "lessThanEqual" ||
                          name == "greaterThanEqual")))) {
            return "bvec" + std::to_string(width(a));
        }
    }
    if (count == 3) {
        if (name == "clamp" && numeric && args[1] == args[2] && (matching || args[1] == scalar(a)))
            return a;
        if (name == "mix" && matching && floating && (args[2] == a || args[2] == "float")) return a;
        if (name == "smoothstep" && matching && floating &&
            (args[2] == a || (a == "float" && isVector(args[2]) && scalar(args[2]) == a)))
            return args[2];
        if (name == "refract" && matching && floating && isVector(a) && args[2] == "float") return a;
    }
    syntaxError(call, "invalid argument types or count for " + name);
}

} // namespace sisl::detail
