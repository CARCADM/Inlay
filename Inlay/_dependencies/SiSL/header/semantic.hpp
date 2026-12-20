#pragma once

#include "parser.hpp"

#include <string>

namespace sisl {

/// Checks a parsed stage in source order. Throws std::runtime_error with line and column.
void validate(const Shader& shader);

/// Checks two individually validated stages in either order. Names label diagnostics only.
/// Throws std::runtime_error for duplicate stages or incompatible inputs or uniforms.
void validateInterfaces(const Shader& first, const std::string& firstPath,
                        const Shader& second, const std::string& secondPath);

} // namespace sisl
