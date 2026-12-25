#pragma once

#include "private/occlusion.hpp"

#include <glad/gl.h>
#include <memory>

// The owning scene target keeps the borrowed attachments alive until HiZ is destroyed.
std::unique_ptr<HiZ::DepthSource> makeDepthSource(int width, int height, int samples,
                                                 GLuint framebuffer, GLuint depth);
