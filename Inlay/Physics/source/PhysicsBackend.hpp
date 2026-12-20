#pragma once

#include "Collisions.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace PhysicsBackend {
void initialize();

/** @brief A centered collision shape with its world pose, shared by queries and body creation. */
struct ShapePose {
    JPH::ShapeRefC shape;
    JPH::Vec3 center;
    JPH::Quat rotation;
};

ShapePose makeShape(const Collision::Shape& shape, const Transform& transform);
}
