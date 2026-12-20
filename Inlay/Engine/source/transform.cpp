#include "transform.hpp"
#include "util.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

Vector Vector2::to3D(float z) const noexcept { return {x, y, z}; }
Vector2 Vector::to2D() const noexcept { return {x, y}; }
glm::vec3 Vector::toGlm() const noexcept { return {x, y, z}; }

glm::mat4 Transform::matrix() const
{
    const Quaternion q = Math::normalize(rotation);
    const glm::mat4 translation = glm::translate(glm::mat4(1.0f), position.toGlm());
    const glm::mat4 orientation = glm::mat4_cast(glm::quat(q.w, q.x, q.y, q.z));
    return glm::scale(translation * orientation, scale.toGlm());
}
