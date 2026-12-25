#include "core.hpp"
#include "private/backend.hpp"
#include "windowpresentation.hpp"

#include <cmath>
#include <stdexcept>

namespace {
graphics::OutputSettings output;

void requireContext()
{
    if (!graphics::device().available())
        throw std::logic_error("Create a Window before configuring frame output");
}

void prepare(std::unique_ptr<windowPresentation::FrameTarget>& target, int width, int height)
{
    if (!output.occlusion && !output.samples && output.gamma == 1.0f &&
        !output.hdr.enabled && !output.bloom.enabled) {
        target.reset();
        return;
    }
    graphics::device().prepareTarget(target, width, height, output);
}

void resetOutput()
{
    output = {};
    windowPresentation::setFramePipeline(nullptr, nullptr);
}
}

void Core::setOcclusionCulling(bool enabled)
{
    requireContext();
    output.occlusion = enabled;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

bool Core::occlusionCulling()
{
    requireContext();
    return output.occlusion;
}

void Core::setHDR(const HDRSettings& settings)
{
    requireContext();
    if (!std::isfinite(settings.exposure) || settings.exposure <= 0)
        throw std::invalid_argument("HDR exposure must be finite and positive");
    output.hdr = settings;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

HDRSettings Core::hdr()
{
    requireContext();
    return output.hdr;
}

void Core::setBloom(const BloomSettings& settings)
{
    requireContext();
    if (!std::isfinite(settings.threshold) || settings.threshold < 0 ||
        !std::isfinite(settings.intensity) || settings.intensity < 0 ||
        !std::isfinite(settings.radius) || settings.radius <= 0 || settings.radius > 4)
        throw std::invalid_argument("Bloom needs finite nonnegative threshold and intensity and radius in (0, 4]");
    output.bloom = settings;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

BloomSettings Core::bloom()
{
    requireContext();
    return output.bloom;
}

void Core::setMSAA(int samples)
{
    requireContext();
    if (samples != 0 && samples != 2 && samples != 4 && samples != 8)
        throw std::invalid_argument("MSAA samples must be 0, 2, 4 or 8");
    if (samples == output.samples) return;
    if (samples && !graphics::device().supportsSamples(samples))
        throw std::invalid_argument("Requested MSAA level is unsupported for scene color or depth");
    output.samples = samples;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

int Core::msaa()
{
    requireContext();
    return output.samples;
}

void Core::setGamma(float gamma)
{
    requireContext();
    if (!std::isfinite(gamma) || gamma <= 0 || !std::isfinite(1.0f / gamma))
        throw std::invalid_argument("Gamma must be positive with a finite reciprocal");
    output.gamma = gamma;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

float Core::gamma()
{
    requireContext();
    return output.gamma;
}
