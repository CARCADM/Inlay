#pragma once

#include <string>
#include <unordered_map>

/// Translated stages and generated uniform, sampler and storage block names mapped to engine inputs.
struct SislShader {
    std::string vertex;
    std::string fragment;
    std::unordered_map<std::string, std::string> aliases;
};

/// Validate and translate the two source snapshots after a disk cache miss.
SislShader compileSislShader(const std::string& filename, const std::string& vertex,
                           const std::string& fragment, bool hlsl = false);
