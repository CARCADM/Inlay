#pragma once

#include "shader.hpp"
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <array>
#include <string>
#include <unordered_map>

class Renderer;

struct Shader::State {
    std::string filename;
    GLuint program = 0;
    bool compute = false;
    bool fromCache = false;
    bool geometry = false;
    bool sceneBuffer = false;
    GLint legacyLimit = 0;
    mutable std::unordered_map<std::string, GLint> locations;
    std::array<GLint, 4> sceneLightArrays{-1, -1, -1, -1};

    void uploadUniforms(const Renderer& mesh, const glm::mat4& viewProjection,
                        const glm::vec3& cameraPosition) const;

    ~State();
    GLint location(const std::string& name) const;
};
