#pragma once

#include "engine_export.hpp"

#include "transform.hpp"
#include <chrono>

/** @brief Float vector, rotation, and scalar operations. */
class Math {
public:
    static ENGINE_API Vector add(Vector a, Vector b) noexcept;
    static ENGINE_API Vector2 add(Vector2 a, Vector2 b) noexcept;
    static ENGINE_API Vector multiply(Vector v, float factor) noexcept;
    static ENGINE_API Vector2 multiply(Vector2 v, float factor) noexcept;
    static ENGINE_API float dot(Vector a, Vector b) noexcept;
    static ENGINE_API float dot(Vector2 a, Vector2 b) noexcept;
    static ENGINE_API Vector cross(Vector a, Vector b) noexcept;
    static ENGINE_API float length(Vector v) noexcept;
    static ENGINE_API float length(Vector2 v) noexcept;
    /** @brief Return a unit vector. Throws for zero or nonfinite input. */
    static ENGINE_API Vector normalize(Vector v);
    static ENGINE_API Vector2 normalize(Vector2 v);
    /** @brief Return a unit quaternion. Throws for zero or nonfinite input. */
    static ENGINE_API Quaternion normalize(Quaternion q);
    /** @brief Compose rotations, applying right first and then left. */
    static ENGINE_API Quaternion compose(Quaternion left, Quaternion right);
    /** @brief Rotate a 3D vector by a quaternion. */
    static ENGINE_API Vector rotate(Vector v, Quaternion rotation);
    /** @brief Rotate an XY vector counterclockwise by degrees. */
    static ENGINE_API Vector2 rotate(Vector2 v, float degrees) noexcept;
    /** @brief Convert X, then Y, then Z angles in degrees to a quaternion. */
    static ENGINE_API Quaternion fromEulerDegrees(Vector degrees);
    /** @brief Return equivalent Euler angles in degrees. At gimbal lock, Z is zero. */
    static ENGINE_API Vector toEulerDegrees(Quaternion rotation);
    static ENGINE_API float radians(float degrees) noexcept;
    static ENGINE_API float degrees(float radians) noexcept;
    static ENGINE_API float sin(float radians) noexcept;
    static ENGINE_API float cos(float radians) noexcept;
    static ENGINE_API float sqrt(float value) noexcept;
};

/** @brief Independent monotonic clock for systems that tick separately from the main frame. */
class FrameClock {
public:
    /** @brief Sample elapsed seconds. The first tick after construction or reset returns zero. */
    ENGINE_API double tick() noexcept;
    /** @brief Return the most recent sample in seconds. */
    double deltaTime() const noexcept { return delta_; }
    /** @brief Clear the previous tick and sample. */
    ENGINE_API void reset() noexcept;
private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point previous_{};
    bool started_ = false;
    double delta_ = 0.0;
};

/** @brief Shared frame timing for the application's event and update loop. */
class Engine {
public:
    /** @brief Return seconds between the two most recent event polls, or zero on the first poll. */
    static ENGINE_API double GetDeltaTime() noexcept;
    /** @brief Accumulated seconds at the latest event poll, constant across draws and windows. */
    static ENGINE_API double elapsedSeconds() noexcept;
    /** @brief Return the same frame interval rounded to float. */
    static ENGINE_API float GetDeltaTimeF() noexcept;
private:
    friend class EventBus;
    friend class Window;
    static void tickFrame() noexcept;
    static void resetFrame() noexcept;
};

/** @brief Projection helpers using framebuffer pixel dimensions. */
class Viewport {
public:
    /** @brief Return width / height. Both pixel dimensions must be positive. */
    static ENGINE_API float aspectRatio(int width, int height);
    /** @brief Center a positive half extent on the shorter axis. Throws for invalid dimensions,
     *  unordered or nonfinite planes, or projection scales outside the float range. */
    static ENGINE_API glm::mat4 orthographic(int width, int height, float halfExtent,
                                  float nearPlane, float farPlane);
};
