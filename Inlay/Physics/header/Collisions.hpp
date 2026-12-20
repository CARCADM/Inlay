#pragma once

#include "engine_export.hpp"

#include "transform.hpp"

#include <optional>
#include <variant>

namespace Collisions {

/** @brief A sphere defined by its world-space center and nonnegative radius. */
struct Sphere {
    Vector center;
    float radius = 0.0f;
};

/** @brief An axis-aligned box. Each minimum coordinate must be at most its maximum. */
struct AABB {
    Vector minimum;
    Vector maximum;
};

/** @brief An oriented box. Half extents lie along the box's local axes.
 *  The orientation rotates local axes into world space and is normalized by the checks. */
struct OBB {
    Vector center;
    Vector halfExtents;
    Quaternion orientation;
};

/** @brief A capsule defined by two world-space cap centers and a nonnegative radius.
 *  Coincident endpoints describe a sphere. */
struct Capsule {
    Vector start;
    Vector end;
    float radius = 0.0f;
};

// All checks include touching surfaces and allow zero radii and zero box extents.
// Inputs must be finite. Invalid bounds, dimensions or a zero quaternion throw
// std::invalid_argument. These queries need no engine state and do not modify the shapes.
[[nodiscard]] ENGINE_API bool checkSphereAgainstSphere(const Sphere& first, const Sphere& second);
[[nodiscard]] ENGINE_API bool checkSphereAgainstAABB(const Sphere& sphere, const AABB& box);
[[nodiscard]] ENGINE_API bool checkSphereAgainstOBB(const Sphere& sphere, const OBB& box);
[[nodiscard]] ENGINE_API bool checkSphereAgainstCapsule(const Sphere& sphere, const Capsule& capsule);
[[nodiscard]] ENGINE_API bool checkAABBAgainstAABB(const AABB& first, const AABB& second);
[[nodiscard]] ENGINE_API bool checkAABBAgainstOBB(const AABB& aabb, const OBB& obb);
[[nodiscard]] ENGINE_API bool checkAABBAgainstCapsule(const AABB& box, const Capsule& capsule);
[[nodiscard]] ENGINE_API bool checkOBBAgainstOBB(const OBB& first, const OBB& second);
[[nodiscard]] ENGINE_API bool checkOBBAgainstCapsule(const OBB& box, const Capsule& capsule);
[[nodiscard]] ENGINE_API bool checkCapsuleAgainstCapsule(const Capsule& first, const Capsule& second);

}

/** @brief The primitive stored by a Collision. */
enum class CollisionType { Sphere, AABB, OBB, Capsule };

/** @brief A world-space separation direction for the caller and the distance to move along it. */
struct CollisionContact {
    Vector normal;
    float penetrationDepth = 0.0f;
};

/** @brief A value-owned primitive collider. The shape is defined in local scene units. */
class Collision {
public:
    using Shape = std::variant<Collisions::Sphere, Collisions::AABB, Collisions::OBB, Collisions::Capsule>;

    explicit ENGINE_API Collision(Shape shape);
    [[nodiscard]] ENGINE_API CollisionType type() const noexcept;

    /** @brief Test for overlap or touching. Default transforms are identity. Invalid inputs throw.
     *  AABBs use translation and per-axis scale and always stay axis-aligned.
     *  Other shapes use translation, rotation and uniform scale. Scales must be finite and nonnegative. */
    [[nodiscard]] ENGINE_API bool overlaps(const Collision& other, const Transform& transform = {},
                                const Transform& otherTransform = {}) const;

    /** @brief Return a contact for overlapping or touching shapes, using the same rules as overlaps().
     *  The normal points in the direction this collider can move to separate from the other.
     *  When several directions are equivalent, one is chosen. Invalid shape or transform data throws. */
    [[nodiscard]] ENGINE_API std::optional<CollisionContact> contact(const Collision& other,
                                                         const Transform& transform = {},
                                                         const Transform& otherTransform = {}) const;

private:
    friend class PhysicsWorld;
    Shape shape_;
};
