#pragma once

#include "Collisions.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace PhysicsBackend {
/** @brief A simulated shape with its world rotation and center offset from the object origin. */
struct ShapePose {
    JPH::ShapeRefC shape;
    JPH::Vec3 centerOffset;
    JPH::Quat rotation;
};

ShapePose makeShape(const Collision::Shape& shape, const Transform& transform);
}
