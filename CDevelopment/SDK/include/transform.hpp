#pragma once

#include "engine_export.hpp"

#include <glm/glm.hpp>

struct Vector;

/** @brief Float vector in the XY plane. */
struct Vector2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vector2() = default;
    constexpr explicit Vector2(float value) : x(value), y(value) {}
    constexpr Vector2(float x, float y) : x(x), y(y) {}
    /** @brief Lift into 3D with a caller-specified Z, defaulting to zero. */
    ENGINE_API Vector to3D(float z = 0.0f) const noexcept;
};

/** @brief Float vector in 3D. Vector2 values lift automatically onto the XY plane. */
struct Vector {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vector() = default;
    constexpr explicit Vector(float value) : x(value), y(value), z(value) {}
    constexpr Vector(float x, float y, float z = 0.0f) : x(x), y(y), z(z) {}
    constexpr Vector(Vector2 xy) : x(xy.x), y(xy.y) {}
    /** @brief Project onto XY, explicitly discarding Z. */
    ENGINE_API Vector2 to2D() const noexcept;
    /** @brief Convert explicitly for APIs that still accept GLM vectors. */
    ENGINE_API glm::vec3 toGlm() const noexcept;
};

using Vector3 = Vector;

/** @brief Float quaternion stored in W, X, Y, Z order. Defaults to identity. */
struct Quaternion {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Quaternion() = default;
    constexpr Quaternion(float w, float x, float y, float z) : w(w), x(x), y(y), z(z) {}
};

/** @brief Persistent right-handed world transform shared by meshes and viewpoints. */
class Transform {
public:
    /** @brief World-space translation in scene units. */
    Vector position;
    /** @brief Orientation. Use Math::fromEulerDegrees to assign Euler angles explicitly. */
    Quaternion rotation;
    /** @brief Local-axis scale. For XY scale, lift with Vector2::to3D(1.0f). */
    Vector scale{1.0f};

    /** @brief Return translation * rotation * scale. Throws for nonfinite components or a zero quaternion. */
    ENGINE_API glm::mat4 matrix() const;
};
