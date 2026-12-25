#include "private/backend.hpp"
#include "private/opengl/device.hpp"

#include <glad/gl.h>
#include <stdexcept>

namespace {
void setEnabled(GLenum capability, bool enabled)
{
    if (enabled) glEnable(capability);
    else glDisable(capability);
}
}

bool graphics::OpenGL::available() noexcept
{
    return glad_glGetString && glGetString(GL_VERSION);
}

GraphicsSettings graphics::OpenGL::settings()
{
    GraphicsSettings settings;
    settings.backfaceCulling = glIsEnabled(GL_CULL_FACE) == GL_TRUE;
    settings.depthTest = glIsEnabled(GL_DEPTH_TEST) == GL_TRUE;

    GLboolean depthWrite = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    settings.depthWrite = depthWrite == GL_TRUE;

    GLint frontFace = GL_CCW;
    glGetIntegerv(GL_FRONT_FACE, &frontFace);
    settings.frontFace = frontFace == GL_CW ? FrontFaceWinding::Clockwise : FrontFaceWinding::CounterClockwise;

    GLint depthComparison = GL_LESS;
    glGetIntegerv(GL_DEPTH_FUNC, &depthComparison);
    settings.depthComparison = depthComparison == GL_LEQUAL ? DepthComparison::LessEqual : DepthComparison::Less;

    GLint polygonMode[2] = {GL_FILL, GL_FILL};
    glGetIntegerv(GL_POLYGON_MODE, polygonMode);
    settings.rasterMode = polygonMode[0] == GL_LINE ? RasterMode::Wireframe : RasterMode::Fill;
    return settings;
}

void graphics::OpenGL::apply(const GraphicsSettings& settings)
{
    glCullFace(GL_BACK);
    glFrontFace(settings.frontFace == FrontFaceWinding::Clockwise ? GL_CW : GL_CCW);
    setEnabled(GL_CULL_FACE, settings.backfaceCulling);
    setEnabled(GL_DEPTH_TEST, settings.depthTest);
    glDepthMask(settings.depthWrite ? GL_TRUE : GL_FALSE);
    glDepthFunc(settings.depthComparison == DepthComparison::LessEqual ? GL_LEQUAL : GL_LESS);
    glPolygonMode(GL_FRONT_AND_BACK, settings.rasterMode == RasterMode::Wireframe ? GL_LINE : GL_FILL);
}

std::vector<unsigned char> graphics::OpenGL::readPixels(int x, int y, int width, int height)
{
    GLint viewport[4], samples = 0;
    glGetIntegerv(GL_VIEWPORT, viewport);
    if (x > viewport[2] - width || y > viewport[3] - height)
        throw std::out_of_range("Pixel region outside the frame");
    std::vector<unsigned char> result(std::size_t(width) * height * 4);
    glGetIntegerv(GL_SAMPLES, &samples);
    if (samples == 0) {
        glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        return result;
    }

    GLint previous = 0, previousBuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &previousBuffer);
    GLuint resolve, color;
    glGenFramebuffers(1, &resolve);
    glGenRenderbuffers(1, &color);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA16F, width, height);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    const auto complete = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (complete) {
        glBlitFramebuffer(x, y, x + width, y + height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, resolve);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
    }
    glBindFramebuffer(GL_FRAMEBUFFER, previous);
    glBindRenderbuffer(GL_RENDERBUFFER, previousBuffer);
    glDeleteFramebuffers(1, &resolve);
    glDeleteRenderbuffers(1, &color);
    if (!complete) throw std::runtime_error("Cannot resolve multisampled scene for readback");
    return result;
}
