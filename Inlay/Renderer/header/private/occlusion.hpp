#pragma once

#include "private/storageBuffer.hpp"
#include "shader.hpp"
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

    HiZ(int width, int height, int samples, GLuint framebuffer, GLuint depth);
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
    int samples_;
    GLuint framebuffer_, depth_;
    Shader reduce_;
    StorageBuffer tiles_;
    std::vector<float> readback_;
    std::vector<Level> levels_;
    Bounds pending_;
    bool dirty_ = false;
    bool ready_ = false;
};
