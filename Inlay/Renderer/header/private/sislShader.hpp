#pragma once

#include <string>
#include <unordered_map>

/// GLSL stages and generated uniform, sampler and storage block names mapped to engine inputs.
struct SislShader {
    std::string vertex;
    std::string fragment;
    std::unordered_map<std::string, std::string> aliases;
};

/// Read a stage once so fingerprinting and compilation use identical bytes.
std::string readSislStage(const std::string& filename);

/// Validate and translate the two source snapshots after a disk cache miss.
SislShader compileSislShader(const std::string& filename, const std::string& vertex,
                           const std::string& fragment);
