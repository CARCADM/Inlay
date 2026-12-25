#include "private/occlusion.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
// Borrowed until another window is selected or this scene target is destroyed.
HiZ* selected = nullptr;
constexpr float depthBias = 0.00001f;
}

HiZ::HiZ(int width, int height, std::unique_ptr<DepthSource> source)
    : size_(width, height), source_(std::move(source))
{
    auto size = (size_ + (tileSize - 1)) / tileSize;
    readback_.resize(size.x * size.y);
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
    return selected && selected->source_->active() ? selected : nullptr;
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
    if (!source_->writesDepth()) return;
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
    source_->read(pending_.low, region, readback_.data());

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
