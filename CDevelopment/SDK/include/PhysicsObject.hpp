#pragma once

#include "engine_export.hpp"

#include "Collisions.hpp"

#include <optional>

/** @brief World-space changes to apply to one object after a collision query. */
struct CollisionResponse {
    Vector positionCorrection;
    Vector velocityChange;
};

/** @brief Contact and responses ordered as caller first, argument second. */
struct CollisionResult {
    CollisionContact contact;
    CollisionResponse first;
    CollisionResponse second;
};

/** @brief Independent body data and pairwise linear collision response. */
class PhysicsObject {
public:
    /** @brief Zero mass makes an immovable body. Restitution is in [0, 1]. */
    explicit ENGINE_API PhysicsObject(Collision collider, float mass = 1.0f, float restitution = 0.0f);

    Collision collider;
    Transform transform;
    /** @brief World-space linear velocity in scene units per second. Ignored for zero mass. */
    Vector velocity;
    /** @brief World-space spin in radians per second. PhysicsWorld applies the axis locks below. */
    Vector angularVelocity;
    /** @brief Finite nonnegative contact friction. Zero makes the surface frictionless. */
    float friction = 0.5f;
    /** @brief Disable rotation around individual world axes at registration. AABBs always lock all axes. */
    bool lockRotationX = false;
    bool lockRotationY = false;
    bool lockRotationZ = false;

    [[nodiscard]] float mass() const noexcept { return mass_; }
    [[nodiscard]] double inverseMass() const noexcept { return inverseMass_; }
    [[nodiscard]] float restitution() const noexcept { return restitution_; }
    /** @brief Set finite nonnegative mass and update inverse mass. Zero makes the body immovable. */
    ENGINE_API void setMass(float mass);
    /** @brief Set the coefficient of restitution. Values outside [0, 1] are invalid. */
    ENGINE_API void setRestitution(float restitution);

    /** @brief Compute separation and a normal impulse without changing either object.
     *  Returns no result for disjoint shapes or a self query. Uses the lower restitution of the two bodies. */
    [[nodiscard]] ENGINE_API std::optional<CollisionResult> testCollision(const PhysicsObject& other) const;

private:
    float mass_ = 1.0f;
    double inverseMass_ = 1.0;
    float restitution_ = 0.0f;
};
