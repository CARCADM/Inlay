#pragma once

#include "private/backend.hpp"
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <array>
#include <string>
#include <unordered_map>

namespace graphics {
struct GlProgram final : Program {
    GLuint program = 0;
    bool fromCache = false;
    bool sceneBuffer = false;
    GLint legacyLimit = 0;
    mutable std::unordered_map<std::string, GLint> locations;
    std::array<GLint, 4> sceneLightArrays{-1, -1, -1, -1};

    void uploadUniforms(const SurfaceDraw& surface) const;
    ~GlProgram() override;
    GLint location(const std::string& name) const;
};
}
