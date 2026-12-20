#include "PhysicsObject.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
glm::dvec3 checkedVelocity(const PhysicsObject& object)
{
    if (object.inverseMass() == 0.0) return glm::dvec3(0.0);
    const auto& velocity = object.velocity;
    if (!std::isfinite(velocity.x) || !std::isfinite(velocity.y) || !std::isfinite(velocity.z))
        throw std::invalid_argument("Physics object velocity must be finite");
    return {velocity.x, velocity.y, velocity.z};
}

Vector responseVector(const glm::dvec3& value)
{
    const double limit = std::numeric_limits<float>::max();
    if (glm::any(glm::greaterThan(glm::abs(value), glm::dvec3(limit))))
        throw std::overflow_error("Collision response exceeds the float range");
    return {static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z)};
}
}

PhysicsObject::PhysicsObject(Collision collider, float mass, float restitution) : collider(collider)
{
    setMass(mass);
    setRestitution(restitution);
}

void PhysicsObject::setMass(float mass)
{
    if (!std::isfinite(mass) || mass < 0.0f)
        throw std::invalid_argument("Physics object mass must be finite and nonnegative");
    mass_ = mass;
    inverseMass_ = mass > 0.0f ? 1.0 / mass : 0.0;
}

void PhysicsObject::setRestitution(float restitution)
{
    if (!std::isfinite(restitution) || restitution < 0.0f || restitution > 1.0f)
        throw std::invalid_argument("Physics object restitution must be in [0, 1]");
    restitution_ = restitution;
}

std::optional<CollisionResult> PhysicsObject::testCollision(const PhysicsObject& other) const
{
    if (this == &other) return std::nullopt;
    const auto relativeVelocity = checkedVelocity(*this) - checkedVelocity(other);
    const auto contact = collider.contact(other.collider, transform, other.transform);
    if (!contact) return std::nullopt;

    CollisionResult result{*contact, {}, {}};
    const double totalInverseMass = inverseMass_ + other.inverseMass_;
    if (totalInverseMass == 0.0) return result;

    const glm::dvec3 normal(contact->normal.x, contact->normal.y, contact->normal.z);
    const double firstShare = inverseMass_ / totalInverseMass;
    const double secondShare = other.inverseMass_ / totalInverseMass;
    result.first.positionCorrection = responseVector(normal * (contact->penetrationDepth * firstShare));
    result.second.positionCorrection = responseVector(normal * (-contact->penetrationDepth * secondShare));

    const double normalSpeed = glm::dot(relativeVelocity, normal);
    if (normalSpeed < 0.0) {
        const double rebound = std::min(restitution_, other.restitution_);
        const double speedChange = -(1.0 + rebound) * normalSpeed;
        result.first.velocityChange = responseVector(normal * (speedChange * firstShare));
        result.second.velocityChange = responseVector(normal * (-speedChange * secondShare));
    }
    return result;
}
