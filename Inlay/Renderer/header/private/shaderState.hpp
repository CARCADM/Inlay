#pragma once

#include "shader.hpp"
#include "private/backend.hpp"

struct Shader::State {
    std::string filename;
    graphics::Handle<graphics::Program> program;
    bool compute = false;
    bool geometry = false;
};
