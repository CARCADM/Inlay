#pragma once

#include "parser.hpp"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace sisl::detail {

// A canonical spelling also identifies user-defined structures and array types.
using Type = std::string;
using ExpressionTypes = std::map<const Expression*, Type>;

bool isTypeName(const Type& type);
bool isMatrix(const Type& type);
bool isResource(const Type& type);
bool isVector(const Type& type);
bool isInteger(const Type& type);
bool isIntrinsic(const std::string& name);
int width(const Type& type);
Type scalar(const Type& type);
Type binaryType(const Token& op, const Type& left, const Type& right);
Type callType(const Token& call, const std::vector<Type>& arguments, Stage stage);
struct Analysis {
    ExpressionTypes types;
    std::set<const Expression*> locals;
};

Analysis analyze(const Shader& shader);

} // namespace sisl::detail
