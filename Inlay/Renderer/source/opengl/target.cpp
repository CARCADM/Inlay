#include "private/backend.hpp"
#include "private/opengl/device.hpp"
#include "builtinShaders.hpp"
#include "private/opengl/depthSource.hpp"
#include "private/opengl/program.hpp"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
bool formatSupports(GLenum format, int samples)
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

// One oversized triangle covers the viewport without an internal diagonal.
class PresentationPass {
public:
    explicit PresentationPass(bool bloom)
        : shader_(graphics::device().compile(builtinShaders::outputVertex, builtinShaders::outputFragment,
                                    "Display pass", {}, {}, true))
    {
        if (bloom) {
            blur_ = graphics::device().compile(builtinShaders::outputVertex, builtinShaders::bloomFragment,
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
        const auto& program = static_cast<const graphics::GlProgram&>(*shader_);
        const auto image = program.location("surfaceTexture");
        const auto adjustment = program.location("outputGamma");
        const auto exposureLocation = program.location("exposure");
        const auto glow = program.location("bloomTexture");
        const auto intensity = program.location("bloomIntensity");
        const auto previous = graphics::device().settings();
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
        graphics::device().apply(settings);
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
            const auto& blur = static_cast<const graphics::GlProgram&>(*blur_);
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
        glUseProgram(static_cast<const graphics::GlProgram&>(program).program);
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
        graphics::device().apply(previous);
    }

private:
    graphics::Handle<graphics::Program> shader_, blur_;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
};

class SceneTarget final : public windowPresentation::FrameTarget {
public:
    SceneTarget(int width, int height, const graphics::OutputSettings& settings)
        : width_(width), height_(height), settings_(settings)
    {
        resolved_.allocate(width, height, 0);
        if (settings_.bloom.enabled) {
            horizontal_.allocate(halfWidth_, halfHeight_, 0, false);
            vertical_.allocate(halfWidth_, halfHeight_, 0, false);
        }
        if (settings_.samples) multisampled_.allocate(width, height, settings_.samples);
        if (settings.occlusion) {
            const auto& scene = settings_.samples ? multisampled_ : resolved_;
            auto source = makeDepthSource(width, height, settings.samples, scene.id(), scene.depth());
            hierarchy_ = std::make_unique<HiZ>(width, height, std::move(source));
        }
    }

    bool matches(int width, int height, const graphics::OutputSettings& settings) const
    {
        return width_ == width && height_ == height && settings_.samples == settings.samples &&
               settings_.bloom.enabled == settings.bloom.enabled && bool(hierarchy_) == settings.occlusion;
    }

    bool linearColor() const noexcept override { return settings_.hdr.enabled || settings_.bloom.enabled; }

    void bind() const override
    {
        glBindFramebuffer(GL_FRAMEBUFFER, settings_.samples ? multisampled_.id() : resolved_.id());
        HiZ::select(hierarchy_.get());
    }

    void finish() const override
    {
        if (settings_.samples) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, multisampled_.id());
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved_.id());
            glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_,
                              GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        // Zero bypasses tone mapping for the original display-encoded path.
        const float exposure = settings_.hdr.enabled ? settings_.hdr.exposure
                                                     : (settings_.bloom.enabled ? 1.0f : 0.0f);
        output_.draw(resolved_.color(), settings_.gamma, exposure, settings_.bloom, horizontal_, vertical_,
                     halfWidth_, halfHeight_);
    }

    void updateSettings(const graphics::OutputSettings& settings)
    {
        if (hierarchy_) hierarchy_->clear();
        settings_ = settings;
    }

private:
    int width_, height_;
    graphics::OutputSettings settings_;
    int halfWidth_ = (width_ + 1) / 2;
    int halfHeight_ = (height_ + 1) / 2;
    Framebuffer resolved_, multisampled_, horizontal_, vertical_;
    PresentationPass output_{settings_.bloom.enabled};
    std::unique_ptr<HiZ> hierarchy_;
};

} // namespace

bool graphics::OpenGL::supportsSamples(int samples)
{
    return formatSupports(GL_RGBA16F, samples) && formatSupports(GL_DEPTH_COMPONENT24, samples);
}

void graphics::OpenGL::prepareTarget(std::unique_ptr<windowPresentation::FrameTarget>& target,
                             int width, int height, const OutputSettings& output)
{
    auto* scene = dynamic_cast<SceneTarget*>(target.get());
    if (scene && scene->matches(width, height, output)) {
        scene->updateSettings(output);
    } else {
        target = std::make_unique<SceneTarget>(width, height, output);
    }
}
