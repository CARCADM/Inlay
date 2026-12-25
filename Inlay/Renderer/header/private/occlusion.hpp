#pragma once

#include <memory>
#include <glm/glm.hpp>
#include <vector>

/** Current-frame maximum-depth hierarchy owned by a single scene target. */
class HiZ {
public:
    // Inclusive tile coordinates. Near-plane crossings use a full-screen, zero-depth fallback.
    struct Bounds {
        glm::ivec2 low{0};
        glm::ivec2 high{0};
        float nearest = 0;
    };

    static constexpr int tileSize = 4;

    // Backend reads the maximum depth across every pixel and sample of each
    // requested tile. Origin is bottom-left, rows tightly packed, depth in [0,1].
    struct DepthSource {
        virtual ~DepthSource() = default;
        virtual bool active() const = 0;
        virtual bool writesDepth() const = 0;
        virtual void read(glm::ivec2 first, glm::ivec2 region, float* output) = 0;
    };

    HiZ(int width, int height, std::unique_ptr<DepthSource> source);
    ~HiZ();
    static void select(HiZ* hierarchy) noexcept;
    static HiZ* current();
    void clear();
    Bounds project(const glm::mat4& clip, glm::vec3 center, glm::vec3 extent) const;
    bool hidden(const Bounds& bounds);
    void recordDraw(const Bounds& bounds);

private:
    struct Level {
        glm::ivec2 size;
        std::vector<float> depth;
        float& at(int x, int y) { return depth[y * size.x + x]; }
    };

    bool covered(const Bounds& bounds) const;
    void refresh();

    glm::ivec2 size_;
    std::unique_ptr<DepthSource> source_;
    std::vector<float> readback_;
    std::vector<Level> levels_;
    Bounds pending_;
    bool dirty_ = false;
    bool ready_ = false;
};
