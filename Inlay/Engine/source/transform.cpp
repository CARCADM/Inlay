#include "transform.hpp"
#include "util.hpp"

#include <cmath>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

Vector Vector2::to3D(float z) const noexcept { return {x, y, z}; }
Vector2 Vector::to2D() const noexcept { return {x, y}; }
glm::vec3 Vector::toGlm() const noexcept { return {x, y, z}; }

glm::mat4 Transform::matrix() const
{
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
        !std::isfinite(scale.x) || !std::isfinite(scale.y) || !std::isfinite(scale.z))
        throw std::invalid_argument("Transform position and scale must be finite");
    const Quaternion q = Math::normalize(rotation);
    auto matrix = glm::mat4_cast(glm::quat(q.w, q.x, q.y, q.z));
    matrix[3] = glm::vec4(position.toGlm(), 1.0f);
    return glm::scale(matrix, scale.toGlm());
}
