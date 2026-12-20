#pragma once

#include "parser.hpp"

#include <string>

namespace sisl {

enum class Target { Glsl, Hlsl, Glsl430 };

/// Validates and translates a parsed stage to GLSL 450/430 core or HLSL source (entry main).
/// For a paired fragment, pass the matching vertex shader to preserve the full HLSL
/// signature. Both trees are borrowed only during this call. Invalid shaders throw
/// std::runtime_error with source coordinates. No files are read or written.
std::string generate(const Shader& shader, Target target, const Shader* vertex = nullptr);

} // namespace sisl
