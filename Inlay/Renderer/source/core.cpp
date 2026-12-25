#include "core.hpp"

#include "private/backend.hpp"
#include "private/backendSelection.hpp"

#include <stdexcept>

namespace {
void requireContext()
{
    if (!graphics::device().available())
        throw std::logic_error("Create a Window before configuring graphics");
}
}

GraphicsSettings Core::graphicsSettings()
{
    requireContext();
    return graphics::device().settings();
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

    graphics::device().apply(settings);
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

GraphicsBackend Core::backend()
{
    return backendSelection::active();
}

GraphicsBackend Core::preferredBackend()
{
    return backendSelection::preferred();
}

void Core::setBackend(GraphicsBackend backend)
{
    backendSelection::save(backend);
}

std::vector<unsigned char> Core::readPixels(int x, int y, int width, int height)
{
    requireContext();
    if (x < 0 || y < 0 || width <= 0 || height <= 0)
        throw std::invalid_argument("Expected a nonempty pixel region with nonnegative coordinates");
    return graphics::device().readPixels(x, y, width, height);
}
