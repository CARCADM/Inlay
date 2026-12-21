#include "private/occlusion.hpp"

#include "private/shaderState.hpp"
#include <algorithm>
#include <cmath>
#include <string>

namespace {
// Borrowed until another window is selected or this scene target is destroyed.
HiZ* selected = nullptr;
constexpr int tileSize = 4;
constexpr float depthBias = 0.00001f;

// SiSL graphics stages cannot fetch individual multisample depths. Reduce the
// actual depth attachment before color resolve so even one uncovered sample wins.
const std::string computeSource = "#version 430 core\n#define TILE " + std::to_string(tileSize) + R"(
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
}

HiZ::HiZ(int width, int height, int samples, GLuint framebuffer, GLuint depth)
    : size_(width, height), samples_(samples), framebuffer_(framebuffer), depth_(depth),
      reduce_(ShaderCompiler::compile({}, {}, "Hi-Z depth reduction", {}, computeSource))
{
    auto size = (size_ + (tileSize - 1)) / tileSize;
    readback_.resize(size.x * size.y);
    tiles_.upload(nullptr, readback_.size() * sizeof(float));
    for (;;) {
        levels_.push_back({size, std::vector<float>(size.x * size.y, 1.0f)});
        if (size == glm::ivec2(1)) break;
        size = (size + 1) / 2;
    }
}

HiZ::~HiZ()
{
    if (selected == this) selected = nullptr;
}

void HiZ::select(HiZ* hierarchy) noexcept
{
    selected = hierarchy;
}

HiZ* HiZ::current()
{
    if (!selected || !glIsEnabled(GL_DEPTH_TEST)) return nullptr;
    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    if (static_cast<GLuint>(framebuffer) != selected->framebuffer_) return nullptr;
    // Line rasterization can extend past the projected triangle bounds.
    GLint polygonMode[2]{};
    glGetIntegerv(GL_POLYGON_MODE, polygonMode);
    return polygonMode[0] == GL_FILL ? selected : nullptr;
}

void HiZ::clear()
{
    if (ready_) {
        for (auto& level : levels_) std::fill(level.depth.begin(), level.depth.end(), 1.0f);
    }
    ready_ = dirty_ = false;
}

HiZ::Bounds HiZ::project(const glm::mat4& clip, glm::vec3 center, glm::vec3 extent) const
{
    const auto last = levels_.front().size - 1;
    glm::vec3 minimum(1), maximum(-1);
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 corner(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1);
        const auto p = clip * glm::vec4(center + extent * corner, 1);
        if (p.w <= 0 || p.z <= -p.w || glm::any(glm::isnan(p)) || glm::any(glm::isinf(p)))
            return {glm::ivec2(0), last, 0};
        const auto ndc = glm::vec3(p) / p.w;
        minimum = glm::min(minimum, ndc);
        maximum = glm::max(maximum, ndc);
    }
    const auto tile = [&](glm::vec2 point, float padding) {
        auto uv = glm::clamp(point * 0.5f + 0.5f, 0.0f, 1.0f);
        auto pixels = uv * glm::vec2(size_) + padding;
        return glm::clamp(glm::ivec2(pixels) / tileSize, glm::ivec2(0), last);
    };
    return {tile(minimum, -0.01f), tile(maximum, 0.01f), minimum.z * 0.5f + 0.5f};
}

void HiZ::recordDraw(const Bounds& bounds)
{
    GLboolean writes = GL_FALSE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &writes);
    if (!writes) return;
    if (!dirty_) {
        pending_ = bounds;
        dirty_ = true;
    } else {
        pending_.low = glm::min(pending_.low, bounds.low);
        pending_.high = glm::max(pending_.high, bounds.high);
        pending_.nearest = std::min(pending_.nearest, bounds.nearest);
    }
}

bool HiZ::hidden(const Bounds& bounds)
{
    if (bounds.nearest <= depthBias) return false;
    // With Less/LessEqual, later draws can only strengthen a previous proof.
    if (ready_ && covered(bounds)) return true;
    if (!dirty_ || bounds.nearest <= pending_.nearest + depthBias ||
        glm::any(glm::lessThan(bounds.high, pending_.low)) ||
        glm::any(glm::greaterThan(bounds.low, pending_.high))) return false;

    // Avoid a GPU round trip if even one corner tile cannot be covered
    // by either the previous snapshot or the new depth writes.
    for (int x : {bounds.low.x, bounds.high.x}) {
        for (int y : {bounds.low.y, bounds.high.y}) {
            const bool pending = x >= pending_.low.x && x <= pending_.high.x &&
                                 y >= pending_.low.y && y <= pending_.high.y;
            if (!pending && levels_.front().at(x, y) + depthBias >= bounds.nearest) return false;
        }
    }
    refresh();
    return covered(bounds);
}

bool HiZ::covered(const Bounds& bounds) const
{
    // Descend only through boundary cells whose extra pixels could obscure
    // a positive result. A hole fully inside the query rules it out at once.
    const auto visit = [&](auto& self, int level, int x, int y) -> bool {
        const auto& grid = levels_[level];
        if (x >= grid.size.x || y >= grid.size.y) return true;
        const glm::ivec2 low(x << level, y << level);
        const auto high = low + ((1 << level) - 1);
        if (glm::any(glm::greaterThan(low, bounds.high)) ||
            glm::any(glm::lessThan(high, bounds.low))) return true;
        if (grid.depth[y * grid.size.x + x] + depthBias < bounds.nearest) return true;
        if (!level || (glm::all(glm::greaterThanEqual(low, bounds.low)) &&
                       glm::all(glm::lessThanEqual(high, bounds.high)))) return false;
        for (int i = 0; i < 4; ++i) {
            if (!self(self, level - 1, 2 * x + i % 2, 2 * y + i / 2)) return false;
        }
        return true;
    };
    return visit(visit, static_cast<int>(levels_.size()) - 1, 0, 0);
}

void HiZ::refresh()
{
    const auto region = pending_.high - pending_.low + 1;
    const auto& program = *reduce_.state_;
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
    glUseProgram(program.program);
    glUniform2i(origin, pending_.low.x, pending_.low.y);
    glUniform2i(extent, region.x, region.y);
    glUniform2i(size, size_.x, size_.y);
    glUniform1i(samples, samples_);
    glDispatchCompute((region.x + 7) / 8, (region.y + 7) / 8, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, region.x * region.y * sizeof(float), readback_.data());
    glUseProgram(glIsProgram(previous) ? previous : 0);
    glBindTexture(target, texture);
    glBindSampler(unit, sampler);
    glActiveTexture(active);

    // Only the touched rectangle and its ancestors need updating.
    auto low = pending_.low;
    auto high = pending_.high;
    for (int y = 0; y < region.y; ++y) {
        std::copy_n(readback_.data() + y * region.x, region.x, &levels_[0].at(low.x, low.y + y));
    }
    for (std::size_t i = 1; i < levels_.size(); ++i) {
        low /= 2;
        high /= 2;
        auto& child = levels_[i - 1];
        for (int y = low.y; y <= high.y; ++y) {
            for (int x = low.x; x <= high.x; ++x) {
                const int right = std::min(x * 2 + 1, child.size.x - 1);
                const int top = std::min(y * 2 + 1, child.size.y - 1);
                levels_[i].at(x, y) = std::max({child.at(x * 2, y * 2), child.at(right, y * 2),
                                                child.at(x * 2, top), child.at(right, top)});
            }
        }
    }
    ready_ = true;
    dirty_ = false;
}
