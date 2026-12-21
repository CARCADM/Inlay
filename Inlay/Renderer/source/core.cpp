#include "core.hpp"

#include <glad/gl.h>
#include <stdexcept>

namespace {
void requireContext()
{
    if (!glad_glGetString || !glGetString(GL_VERSION))
        throw std::logic_error("Create a Window before configuring graphics");
}

void setEnabled(GLenum capability, bool enabled)
{
    if (enabled) glEnable(capability);
    else glDisable(capability);
}
}

GraphicsSettings Core::graphicsSettings()
{
    requireContext();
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

void Core::setGraphicsSettings(const GraphicsSettings& settings)
{
    requireContext();
    if ((settings.frontFace != FrontFaceWinding::CounterClockwise &&
         settings.frontFace != FrontFaceWinding::Clockwise) ||
        (settings.depthComparison != DepthComparison::Less &&
         settings.depthComparison != DepthComparison::LessEqual) ||
        (settings.rasterMode != RasterMode::Fill && settings.rasterMode != RasterMode::Wireframe))
        throw std::invalid_argument("Unsupported graphics setting");

    glCullFace(GL_BACK);
    glFrontFace(settings.frontFace == FrontFaceWinding::Clockwise ? GL_CW : GL_CCW);
    setEnabled(GL_CULL_FACE, settings.backfaceCulling);
    setEnabled(GL_DEPTH_TEST, settings.depthTest);
    glDepthMask(settings.depthWrite ? GL_TRUE : GL_FALSE);
    glDepthFunc(settings.depthComparison == DepthComparison::LessEqual ? GL_LEQUAL : GL_LESS);
    glPolygonMode(GL_FRONT_AND_BACK, settings.rasterMode == RasterMode::Wireframe ? GL_LINE : GL_FILL);
}

void Core::setBackfaceCulling(bool enabled)
{
    auto settings = graphicsSettings();
    settings.backfaceCulling = enabled;
    setGraphicsSettings(settings);
}

void Core::resetGraphicsSettings()
{
    setGraphicsSettings({});
    setMSAA(0);
    setOcclusionCulling(false);
    setGamma(1.0f);
    setHDR({});
    setBloom({});
}
