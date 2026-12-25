#include "private/opengl/depthSource.hpp"
#include "private/opengl/program.hpp"
#include "private/opengl/storageBuffer.hpp"

#include <string>

namespace {
// SiSL graphics stages cannot fetch individual multisample depths. Reduce the
// actual depth attachment before color resolve so even one uncovered sample wins.
const std::string computeSource = "#version 430 core\n#define TILE " + std::to_string(HiZ::tileSize) + R"(
layout(local_size_x=8, local_size_y=8) in;
layout(binding=0) uniform sampler2D singleDepth;
layout(binding=1) uniform sampler2DMS multiDepth;
layout(std430, binding=1) writeonly buffer Tiles { float depths[]; };
uniform ivec2 origin;
uniform ivec2 region;
uniform ivec2 sizePixels;
uniform int sampleCount;

void main()
{
    ivec2 tile = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(tile, region))) return;
    ivec2 first = (origin + tile) * TILE;
    ivec2 end = min(first + TILE, sizePixels);
    float farthest = 0.0;
    for (int y = first.y; y < end.y; ++y) {
        for (int x = first.x; x < end.x; ++x) {
            if (sampleCount == 0) {
                farthest = max(farthest, texelFetch(singleDepth, ivec2(x,y), 0).r);
            } else {
                for (int i = 0; i < sampleCount; ++i)
                    farthest = max(farthest, texelFetch(multiDepth, ivec2(x,y), i).r);
            }
        }
    }
    depths[tile.y * region.x + tile.x] = farthest;
}
)";

class DepthReader final : public HiZ::DepthSource {
public:
    DepthReader(int width, int height, int samples, GLuint framebuffer, GLuint depth)
        : size_(width, height), samples_(samples), framebuffer_(framebuffer), depth_(depth),
          reduce_(graphics::device().compile({}, {}, "Hi-Z depth reduction", {}, computeSource))
    {
        const auto grid = (size_ + (HiZ::tileSize - 1)) / HiZ::tileSize;
        tiles_.upload(nullptr, grid.x * grid.y * sizeof(float));
    }

    bool active() const override
    {
        if (!glIsEnabled(GL_DEPTH_TEST)) return false;
        GLint framebuffer = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
        if (static_cast<GLuint>(framebuffer) != framebuffer_) return false;
        // Line rasterization can extend past the projected triangle bounds.
        GLint polygonMode[2]{};
        glGetIntegerv(GL_POLYGON_MODE, polygonMode);
        return polygonMode[0] == GL_FILL;
    }

    bool writesDepth() const override
    {
        GLboolean writes = GL_FALSE;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &writes);
        return writes == GL_TRUE;
    }

    void read(glm::ivec2 first, glm::ivec2 region, float* output) override
    {
        const auto& program = static_cast<const graphics::GlProgram&>(*reduce_);
        const auto origin = program.location("origin");
        const auto extent = program.location("region");
        const auto size = program.location("sizePixels");
        const auto samples = program.location("sampleCount");
        const GLenum target = samples_ ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
        const GLuint unit = samples_ ? 1 : 0;
        ScopedStorageBinding binding(1, tiles_.name());
        GLint previous = 0, active = 0, texture = 0, sampler = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glActiveTexture(GL_TEXTURE0 + unit);
        glGetIntegerv(samples_ ? GL_TEXTURE_BINDING_2D_MULTISAMPLE : GL_TEXTURE_BINDING_2D, &texture);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
        glBindSampler(unit, 0);
        glBindTexture(target, depth_);
        glUseProgram(static_cast<const graphics::GlProgram&>(program).program);
        glUniform2i(origin, first.x, first.y);
        glUniform2i(extent, region.x, region.y);
        glUniform2i(size, size_.x, size_.y);
        glUniform1i(samples, samples_);
        glDispatchCompute((region.x + 7) / 8, (region.y + 7) / 8, 1);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, region.x * region.y * sizeof(float), output);
        glUseProgram(glIsProgram(previous) ? previous : 0);
        glBindTexture(target, texture);
        glBindSampler(unit, sampler);
        glActiveTexture(active);
    }

private:
    glm::ivec2 size_;
    int samples_;
    GLuint framebuffer_, depth_;
    graphics::Handle<graphics::Program> reduce_;
    StorageBuffer tiles_;
};
}

std::unique_ptr<HiZ::DepthSource> makeDepthSource(int width, int height, int samples,
                                                 GLuint framebuffer, GLuint depth)
{
    return std::make_unique<DepthReader>(width, height, samples, framebuffer, depth);
}
