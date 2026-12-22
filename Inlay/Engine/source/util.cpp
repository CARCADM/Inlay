#include "util.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace {
double elapsed = 0;

FrameClock& engineClock()
{
    static FrameClock clock;
    return clock;
}
}

Vector Math::add(Vector a, Vector b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vector2 Math::add(Vector2 a, Vector2 b) noexcept { return {a.x + b.x, a.y + b.y}; }
Vector Math::multiply(Vector v, float factor) noexcept { return {v.x * factor, v.y * factor, v.z * factor}; }
Vector2 Math::multiply(Vector2 v, float factor) noexcept { return {v.x * factor, v.y * factor}; }
float Math::dot(Vector a, Vector b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Math::dot(Vector2 a, Vector2 b) noexcept { return a.x * b.x + a.y * b.y; }
Vector Math::cross(Vector a, Vector b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float Math::length(Vector v) noexcept { return std::hypot(v.x, v.y, v.z); }
float Math::length(Vector2 v) noexcept { return std::hypot(v.x, v.y); }

Vector Math::normalize(Vector v)
{
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        throw std::invalid_argument("Cannot normalize a nonfinite vector");
    const float largest = std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
    if (largest == 0.0f) throw std::invalid_argument("Cannot normalize a zero vector");
    const Vector scaled{v.x / largest, v.y / largest, v.z / largest};
    return multiply(scaled, 1.0f / length(scaled));
}
Vector2 Math::normalize(Vector2 v) { return normalize(v.to3D()).to2D(); }

Quaternion Math::normalize(Quaternion q)
{
    if (!std::isfinite(q.w) || !std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z))
        throw std::invalid_argument("Rotation quaternion must be finite");
    const float largest = std::max({std::abs(q.w), std::abs(q.x), std::abs(q.y), std::abs(q.z)});
    if (largest == 0.0f) throw std::invalid_argument("Rotation quaternion cannot be zero");
    const glm::quat unit = glm::normalize(glm::quat(q.w / largest, q.x / largest,
                                                   q.y / largest, q.z / largest));
    return {unit.w, unit.x, unit.y, unit.z};
}

Quaternion Math::compose(Quaternion left, Quaternion right)
{
    left = normalize(left);
    right = normalize(right);
    const glm::quat result = glm::quat(left.w, left.x, left.y, left.z)
                          * glm::quat(right.w, right.x, right.y, right.z);
    return {result.w, result.x, result.y, result.z};
}

Vector Math::rotate(Vector v, Quaternion rotation)
{
    const Quaternion q = normalize(rotation);
    const glm::vec3 result = glm::quat(q.w, q.x, q.y, q.z) * v.toGlm();
    return {result.x, result.y, result.z};
}
Vector2 Math::rotate(Vector2 v, float degrees) noexcept
{
    const float angle = radians(degrees);
    const float sine = sin(angle);
    const float cosine = cos(angle);
    return {cosine * v.x - sine * v.y, sine * v.x + cosine * v.y};
}

Quaternion Math::fromEulerDegrees(Vector angles)
{
    if (!std::isfinite(angles.x) || !std::isfinite(angles.y) || !std::isfinite(angles.z))
        throw std::invalid_argument("Euler angles must be finite");
    const glm::quat q(glm::radians(angles.toGlm()));
    return {q.w, q.x, q.y, q.z};
}
Vector Math::toEulerDegrees(Quaternion rotation)
{
    const Quaternion q = normalize(rotation);
    // Near the poles small matrix entries determine X and Z. Constructing them
    // in float loses the relationship between the two angles through cancellation.
    const auto unit = glm::normalize(glm::dquat(q.w, q.x, q.y, q.z));
    const auto matrix = glm::mat3_cast(unit);
    const double cosY = std::hypot(matrix[0][0], matrix[0][1]);
    const double y = std::atan2(-matrix[0][2], cosY);
    const auto angle = [](double radians) { return static_cast<float>(glm::degrees(radians)); };
    // At gimbal lock choose an equivalent rotation with Z = 0.
    if (cosY <= 1e-6)
        return {angle(std::atan2(-matrix[2][1], matrix[1][1])), angle(y), 0.0f};
    return {angle(std::atan2(matrix[1][2], matrix[2][2])), angle(y),
            angle(std::atan2(matrix[0][1], matrix[0][0]))};
}

float Math::radians(float value) noexcept { return glm::radians(value); }
float Math::degrees(float value) noexcept { return glm::degrees(value); }
float Math::sin(float angle) noexcept { return std::sin(angle); }
float Math::cos(float angle) noexcept { return std::cos(angle); }
float Math::sqrt(float value) noexcept { return std::sqrt(value); }

double FrameClock::tick() noexcept
{
    const auto now = Clock::now();
    delta_ = started_ ? std::chrono::duration<double>(now - previous_).count() : 0.0;
    previous_ = now;
    started_ = true;
    return delta_;
}
void FrameClock::reset() noexcept
{
    started_ = false;
    delta_ = 0.0;
}
double Engine::GetDeltaTime() noexcept { return engineClock().deltaTime(); }
float Engine::GetDeltaTimeF() noexcept { return static_cast<float>(GetDeltaTime()); }
double Engine::elapsedSeconds() noexcept { return elapsed; }
void Engine::tickFrame() noexcept { elapsed += engineClock().tick(); }
void Engine::resetFrame() noexcept { engineClock().reset(); }

float Viewport::aspectRatio(int width, int height)
{
    if (width <= 0 || height <= 0) throw std::invalid_argument("Viewport dimensions must be positive");
    return static_cast<float>(width) / static_cast<float>(height);
}
glm::mat4 Viewport::orthographic(int width, int height, float halfExtent, float nearPlane, float farPlane)
{
    const float aspect = aspectRatio(width, height);
    if (!std::isfinite(halfExtent) || halfExtent <= 0.0f ||
        !std::isfinite(nearPlane) || !std::isfinite(farPlane) || nearPlane >= farPlane)
        throw std::invalid_argument("Orthographic projection needs a positive finite extent and ordered finite depth planes");
    // Sums and differences of finite float planes can overflow before division.
    const double xExtent = static_cast<double>(halfExtent) * std::max(1.0f, aspect);
    const double yExtent = static_cast<double>(halfExtent) * std::max(1.0f, 1.0f / aspect);
    const auto projection = glm::ortho(-xExtent, xExtent, -yExtent, yExtent,
                                       static_cast<double>(nearPlane), static_cast<double>(farPlane));
    for (int axis = 0; axis < 3; ++axis) {
        const auto scale = std::abs(projection[axis][axis]);
        if (scale > std::numeric_limits<float>::max() || static_cast<float>(scale) == 0.0f)
            throw std::invalid_argument("Orthographic scale is outside the supported float range");
    }
    return glm::mat4(projection);
}
