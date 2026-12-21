#include "core.hpp"
#include "builtinShaders.hpp"
#include "private/occlusion.hpp"
#include "private/shaderState.hpp"
#include "windowpresentation.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
int sampleCount = 0;
bool occlusionEnabled = false;
float displayGamma = 1.0f;
HDRSettings hdrSettings;
BloomSettings bloomSettings;

void requireContext()
{
    if (!glad_glGetString || !glGetString(GL_VERSION))
        throw std::logic_error("Create a Window before configuring frame output");
}

bool supportsSamples(GLenum format, int samples)
{
    GLint count = 0;
    glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, format, GL_NUM_SAMPLE_COUNTS, 1, &count);
    std::vector<GLint> values(count);
    if (count) glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, format, GL_SAMPLES, count, values.data());
    return std::find(values.begin(), values.end(), samples) != values.end();
}

// Both targets use identical formats so a single blit resolves color and depth.
class Framebuffer {
public:
    Framebuffer() = default;
    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;

    ~Framebuffer()
    {
        glDeleteFramebuffers(1, &id_);
        glDeleteTextures(1, &color_);
        glDeleteTextures(1, &depth_);
    }

    void allocate(int width, int height, int samples, bool withDepth = true)
    {
        const GLenum target = samples ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
        GLint previous = 0;
        glGetIntegerv(samples ? GL_TEXTURE_BINDING_2D_MULTISAMPLE : GL_TEXTURE_BINDING_2D, &previous);
        glGenFramebuffers(1, &id_);
        if (!id_) throw std::runtime_error("Cannot allocate scene framebuffer");
        glBindFramebuffer(GL_FRAMEBUFFER, id_);
        auto attach = [&](GLuint& image, GLenum format, GLenum point) {
            glGenTextures(1, &image);
            glBindTexture(target, image);
            if (samples) {
                glTexStorage2DMultisample(target, samples, format, width, height, GL_TRUE);
            } else {
                glTexStorage2D(target, 1, format, width, height);
                glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
            glFramebufferTexture2D(GL_FRAMEBUFFER, point, target, image, 0);
        };
        attach(color_, GL_RGBA16F, GL_COLOR_ATTACHMENT0);
        if (withDepth) attach(depth_, GL_DEPTH_COMPONENT24, GL_DEPTH_ATTACHMENT);
        glBindTexture(target, previous);
        const auto status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!color_ || (withDepth && !depth_) || status != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Cannot allocate scene color and depth textures at this size and MSAA level");
    }

    GLuint id() const noexcept { return id_; }
    GLuint depth() const noexcept { return depth_; }
    GLuint color() const noexcept { return color_; }

private:
    GLuint id_ = 0;
    GLuint color_ = 0;
    GLuint depth_ = 0;
};
}

// One oversized triangle covers the viewport without an internal diagonal.
class PresentationPass {
public:
    explicit PresentationPass(bool bloom)
        : shader_(ShaderCompiler::compile(builtinShaders::outputVertex, builtinShaders::outputFragment,
                                          "Display pass", {}, {}, true))
    {
        if (bloom) {
            blur_ = ShaderCompiler::compile(builtinShaders::outputVertex, builtinShaders::bloomFragment,
                                            "Bloom pass", {}, {}, true);
        }
        const float vertices[] = {-1,-1,0, 3,-1,0, -1,3,0};
        GLint array = 0, buffer = 0;
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &array);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
        if (!vao_ || !vbo_) {
            glDeleteBuffers(1, &vbo_);
            glDeleteVertexArrays(1, &vao_);
            throw std::runtime_error("Cannot allocate display triangle");
        }
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBindVertexArray(array);
    }

    PresentationPass(const PresentationPass&) = delete;
    PresentationPass& operator=(const PresentationPass&) = delete;

    ~PresentationPass()
    {
        glDeleteBuffers(1, &vbo_);
        glDeleteVertexArrays(1, &vao_);
    }

    void draw(GLuint color, float gamma, float exposure, const BloomSettings& bloom,
              const Framebuffer& horizontal, const Framebuffer& vertical, int width, int height) const
    {
        const auto& program = *shader_.state_;
        const auto image = program.location("surfaceTexture");
        const auto adjustment = program.location("outputGamma");
        const auto exposureLocation = program.location("exposure");
        const auto glow = program.location("bloomTexture");
        const auto intensity = program.location("bloomIntensity");
        const auto previous = Core::graphicsSettings();
        GLint viewport[4], secondTexture = 0, secondSampler = 0;
        glGetIntegerv(GL_VIEWPORT, viewport);
        GLint unit = 0, texture = 0, sampler = 0, array = 0, current = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &current);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &array);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
        GraphicsSettings settings;
        settings.depthTest = false;
        settings.depthWrite = false;
        Core::setGraphicsSettings(settings);
        glBindTexture(GL_TEXTURE_2D, color);
        glBindSampler(0, 0);
        glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE1);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &secondTexture);
        glGetIntegerv(GL_SAMPLER_BINDING, &secondSampler);
        glBindSampler(1, 0);
        glBindTexture(GL_TEXTURE_2D, vertical.color());
        glActiveTexture(GL_TEXTURE0);

        if (bloom.enabled && bloom.intensity > 0) {
            const auto& blur = *blur_.state_;
            glViewport(0, 0, width, height);
            glUseProgram(blur.program);
            glUniform1i(blur.location("surfaceTexture"), 0);
            glBindFramebuffer(GL_FRAMEBUFFER, horizontal.id());
            glUniform2f(blur.location("stepUV"), bloom.radius / width, 0);
            glUniform1f(blur.location("threshold"), bloom.threshold);
            glDrawArrays(GL_TRIANGLES, 0, 3);

            glBindFramebuffer(GL_FRAMEBUFFER, vertical.id());
            glBindTexture(GL_TEXTURE_2D, horizontal.color());
            glUniform2f(blur.location("stepUV"), 0, bloom.radius / height);
            glUniform1f(blur.location("threshold"), 0);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
            glBindTexture(GL_TEXTURE_2D, color);
        }
        glUseProgram(program.program);
        glUniform1i(image, 0);
        glUniform1f(adjustment, gamma);
        glUniform1f(exposureLocation, exposure);
        glUniform1i(glow, 1);
        glUniform1f(intensity, bloom.enabled ? bloom.intensity : 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(array);
        glUseProgram(glIsProgram(current) ? current : 0);
        glBindSampler(0, sampler);
        glBindTexture(GL_TEXTURE_2D, texture);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, secondTexture);
        glBindSampler(1, secondSampler);
        glActiveTexture(unit);
        Core::setGraphicsSettings(previous);
    }

private:
    Shader shader_, blur_;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
};

namespace {
class SceneTarget final : public windowPresentation::FrameTarget {
public:
    SceneTarget(int width, int height) : width_(width), height_(height), samples_(sampleCount)
    {
        resolved_.allocate(width, height, 0);
        if (bloom_.enabled) {
            horizontal_.allocate(halfWidth_, halfHeight_, 0, false);
            vertical_.allocate(halfWidth_, halfHeight_, 0, false);
        }
        if (samples_) multisampled_.allocate(width, height, samples_);
        if (occlusionEnabled) {
            const auto& scene = samples_ ? multisampled_ : resolved_;
            hierarchy_ = std::make_unique<HiZ>(width, height, samples_, scene.id(), scene.depth());
        }
    }

    bool matches(int width, int height) const
    {
        return width_ == width && height_ == height && samples_ == sampleCount &&
               bloom_.enabled == bloomSettings.enabled && bool(hierarchy_) == occlusionEnabled;
    }

    bool linearColor() const noexcept override { return hdr_.enabled || bloom_.enabled; }

    void bind() const override
    {
        glBindFramebuffer(GL_FRAMEBUFFER, samples_ ? multisampled_.id() : resolved_.id());
        HiZ::select(hierarchy_.get());
    }

    void finish() const override
    {
        if (samples_) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, multisampled_.id());
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved_.id());
            glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_,
                              GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        // Zero bypasses tone mapping for the original display-encoded path.
        const float exposure = hdr_.enabled ? hdr_.exposure : (bloom_.enabled ? 1.0f : 0.0f);
        output_.draw(resolved_.color(), gamma_, exposure, bloom_, horizontal_, vertical_,
                     halfWidth_, halfHeight_);
    }

    void updateSettings()
    {
        if (hierarchy_) hierarchy_->clear();
        gamma_ = displayGamma;
        hdr_ = hdrSettings;
        bloom_ = bloomSettings;
    }

private:
    int width_, height_, samples_;
    float gamma_ = displayGamma;
    HDRSettings hdr_ = hdrSettings;
    BloomSettings bloom_ = bloomSettings;
    int halfWidth_ = (width_ + 1) / 2;
    int halfHeight_ = (height_ + 1) / 2;
    Framebuffer resolved_, multisampled_, horizontal_, vertical_;
    PresentationPass output_{bloom_.enabled};
    std::unique_ptr<HiZ> hierarchy_;
};

void prepare(std::unique_ptr<windowPresentation::FrameTarget>& target, int width, int height)
{
    if (!occlusionEnabled && !sampleCount && displayGamma == 1.0f && !hdrSettings.enabled && !bloomSettings.enabled) {
        target.reset();
        return;
    }
    auto* scene = dynamic_cast<SceneTarget*>(target.get());
    if (scene && scene->matches(width, height)) {
        scene->updateSettings();
    } else {
        target = std::make_unique<SceneTarget>(width, height);
    }
}

void resetOutput()
{
    sampleCount = 0;
    occlusionEnabled = false;
    displayGamma = 1.0f;
    hdrSettings = {};
    bloomSettings = {};
    windowPresentation::setFramePipeline(nullptr, nullptr);
}
}

void Core::setOcclusionCulling(bool enabled)
{
    requireContext();
    occlusionEnabled = enabled;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

bool Core::occlusionCulling()
{
    requireContext();
    return occlusionEnabled;
}

void Core::setHDR(const HDRSettings& settings)
{
    requireContext();
    if (!std::isfinite(settings.exposure) || settings.exposure <= 0)
        throw std::invalid_argument("HDR exposure must be finite and positive");
    hdrSettings = settings;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

HDRSettings Core::hdr()
{
    requireContext();
    return hdrSettings;
}

void Core::setBloom(const BloomSettings& settings)
{
    requireContext();
    if (!std::isfinite(settings.threshold) || settings.threshold < 0 ||
        !std::isfinite(settings.intensity) || settings.intensity < 0 ||
        !std::isfinite(settings.radius) || settings.radius <= 0 || settings.radius > 4)
        throw std::invalid_argument("Bloom needs finite nonnegative threshold and intensity and radius in (0, 4]");
    bloomSettings = settings;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

BloomSettings Core::bloom()
{
    requireContext();
    return bloomSettings;
}

void Core::setMSAA(int samples)
{
    requireContext();
    if (samples != 0 && samples != 2 && samples != 4 && samples != 8)
        throw std::invalid_argument("MSAA samples must be 0, 2, 4 or 8");
    if (samples == sampleCount) return;
    if (samples && (!supportsSamples(GL_RGBA16F, samples) || !supportsSamples(GL_DEPTH_COMPONENT24, samples)))
        throw std::invalid_argument("Requested MSAA level is unsupported for scene color or depth");
    sampleCount = samples;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

int Core::msaa()
{
    requireContext();
    return sampleCount;
}

void Core::setGamma(float gamma)
{
    requireContext();
    if (!std::isfinite(gamma) || gamma <= 0 || !std::isfinite(1.0f / gamma))
        throw std::invalid_argument("Gamma must be positive with a finite reciprocal");
    displayGamma = gamma;
    windowPresentation::setFramePipeline(prepare, resetOutput);
}

float Core::gamma()
{
    requireContext();
    return displayGamma;
}
