#include "Collisions.hpp"
#include "PhysicsBackend.hpp"

#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace Collisions {
namespace {
using glm::dvec3;

struct Box {
    dvec3 center;
    dvec3 halfExtents;
    glm::dmat3 axes{1.0};
};

struct Segment {
    dvec3 start;
    dvec3 end;
};

struct RoundedSegment {
    Segment segment;
    double radius;
};

struct Contact {
    dvec3 normal{0.0};
    double depth = std::numeric_limits<double>::infinity();
};

// Widen before subtracting or squaring so the full finite float input range is usable.
dvec3 checkedPoint(Vector point)
{
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
        throw std::invalid_argument("Collision coordinates must be finite");
    return {point.x, point.y, point.z};
}

double checkedRadius(float radius)
{
    if (!std::isfinite(radius) || radius < 0.0f)
        throw std::invalid_argument("Collision radius must be finite and nonnegative");
    return radius;
}

void checkBounds(const dvec3& minimum, const dvec3& maximum)
{
    if (glm::any(glm::greaterThan(minimum, maximum)))
        throw std::invalid_argument("AABB minimum must not exceed maximum");
}

Box makeBox(const AABB& box)
{
    const auto minimum = checkedPoint(box.minimum);
    const auto maximum = checkedPoint(box.maximum);
    checkBounds(minimum, maximum);
    return {(minimum + maximum) * 0.5, (maximum - minimum) * 0.5};
}

glm::dquat rotation(Quaternion value)
{
    const glm::dquat quaternion(value.w, value.x, value.y, value.z);
    const double lengthSquared = glm::dot(quaternion, quaternion);
    if (!std::isfinite(lengthSquared) || lengthSquared == 0.0)
        throw std::invalid_argument("Collision rotation must be a finite, nonzero quaternion");
    return quaternion / std::sqrt(lengthSquared);
}

Box makeBox(const OBB& box)
{
    const auto center = checkedPoint(box.center);
    const auto halfExtents = checkedPoint(box.halfExtents);
    if (glm::any(glm::lessThan(halfExtents, dvec3(0.0))))
        throw std::invalid_argument("OBB half extents must be nonnegative");

    return {center, halfExtents, glm::mat3_cast(rotation(box.orientation))};
}

Segment makeSegment(const Capsule& capsule)
{
    return {checkedPoint(capsule.start), checkedPoint(capsule.end)};
}

double squaredLength(const dvec3& value)
{
    return glm::dot(value, value);
}

dvec3 pointSegmentOffset(const dvec3& point, const Segment& segment)
{
    const auto direction = segment.end - segment.start;
    const auto offset = point - segment.start;
    const double lengthSquared = squaredLength(direction);
    if (lengthSquared == 0.0) return offset;
    const double projection = glm::dot(offset, direction);
    if (projection <= 0.0) return offset;
    if (projection >= lengthSquared) return point - segment.end;
    return offset - direction * (projection / lengthSquared);
}

double pointBoxDistanceSquared(const dvec3& point, const dvec3& minimum, const dvec3& maximum)
{
    return squaredLength(point - glm::clamp(point, minimum, maximum));
}

dvec3 toLocal(const dvec3& point, const Box& box)
{
    return glm::transpose(box.axes) * (point - box.center);
}

// Retain the shallowest projected overlap on a unit axis. offset points from
// the second shape to the first, so the normal moves the first shape outward.
void keepShallower(Contact& contact, const dvec3& axis, double offset, double overlap)
{
    const double lengthSquared = squaredLength(axis);
    if (lengthSquared == 0.0) return;
    const double length = std::sqrt(lengthSquared);
    const double depth = overlap / length;
    if (depth < contact.depth) {
        contact.depth = depth;
        contact.normal = axis * ((offset < 0.0 ? -1.0 : 1.0) / length);
    }
}

bool boxesOverlap(const Box& first, const Box& second, Contact* contact = nullptr)
{
    const auto offset = first.center - second.center;
    const auto firstProjection = glm::transpose(first.axes);
    const auto secondProjection = glm::transpose(second.axes);
    const auto separates = [&](const dvec3& axis) {
        // SAT projections scale together. Cross axes need no normalization.
        const double firstRadius = glm::dot(first.halfExtents, glm::abs(firstProjection * axis));
        const double secondRadius = glm::dot(second.halfExtents, glm::abs(secondProjection * axis));
        const double projection = glm::dot(offset, axis);
        const double overlap = firstRadius + secondRadius - std::abs(projection);
        if (overlap < 0.0) return true;
        if (contact) keepShallower(*contact, axis, projection, overlap);
        return false;
    };

    for (int axis = 0; axis < 3; ++axis) {
        if (separates(first.axes[axis]) || separates(second.axes[axis]))
            return false;
    }
    for (const auto& firstAxis : {first.axes[0], first.axes[1], first.axes[2]}) {
        for (const auto& secondAxis : {second.axes[0], second.axes[1], second.axes[2]}) {
            if (separates(glm::cross(firstAxis, secondAxis)))
                return false;
        }
    }
    return true;
}

dvec3 closestSegmentBoxOffset(const Segment& segment, const dvec3& minimum, const dvec3& maximum,
                              double overlapThreshold = -1.0)
{
    const auto direction = segment.end - segment.start;
    if (segment.start == segment.end)
        return segment.start - glm::clamp(segment.start, minimum, maximum);
    // Collect the slab crossings. Between crossings the same coordinates contribute
    // to the squared distance, making it a quadratic on each interval.
    std::array<double, 8> cuts{0.0, 1.0};
    std::size_t count = 2;
    double enter = 0.0;
    double exit = 1.0;
    for (int axis = 0; axis < 3; ++axis) {
        const double origin = segment.start[axis];
        if (direction[axis] == 0.0) {
            if (origin < minimum[axis] || origin > maximum[axis])
                exit = -1.0;
            continue;
        }
        const double first = (minimum[axis] - origin) / direction[axis];
        const double second = (maximum[axis] - origin) / direction[axis];
        enter = std::max(enter, std::min(first, second));
        exit = std::min(exit, std::max(first, second));
        if (first > 0.0 && first < 1.0) cuts[count++] = first;
        if (second > 0.0 && second < 1.0) cuts[count++] = second;
    }
    if (enter <= exit) return dvec3(0.0);

    std::sort(cuts.data(), cuts.data() + count);
    double closestDistance = std::numeric_limits<double>::infinity();
    dvec3 closestOffset(0.0);
    for (std::size_t i = 1; i < count; ++i) {
        const double low = cuts[i - 1];
        const double high = cuts[i];
        const auto middle = segment.start + direction * ((low + high) * 0.5);
        const auto closest = glm::clamp(middle, minimum, maximum);
        double slope = 0.0;
        double curvature = 0.0;
        for (int axis = 0; axis < 3; ++axis) {
            if (middle[axis] == closest[axis]) continue;
            slope += direction[axis] * (segment.start[axis] - closest[axis]);
            curvature += direction[axis] * direction[axis];
        }
        const double parameter = curvature > 0.0 ? std::clamp(-slope / curvature, low, high) : low;
        const auto point = parameter == 1.0 ? segment.end : segment.start + direction * parameter;
        const auto offset = point - glm::clamp(point, minimum, maximum);
        const double distance = squaredLength(offset);
        if (distance <= overlapThreshold) return offset;
        if (distance < closestDistance) {
            closestDistance = distance;
            closestOffset = offset;
        }
    }
    return closestOffset;
}

bool segmentOverlapsBox(const Segment& segment, const dvec3& minimum, const dvec3& maximum,
                        double radius)
{
    // Cheap broad rejection before evaluating the rounded corners and edges.
    if (glm::any(glm::lessThan(glm::max(segment.start, segment.end), minimum - radius)) ||
        glm::any(glm::greaterThan(glm::min(segment.start, segment.end), maximum + radius)))
        return false;
    const double radiusSquared = radius * radius;
    return squaredLength(closestSegmentBoxOffset(segment, minimum, maximum, radiusSquared)) <= radiusSquared;
}

// Closest offset between the infinite lines, if both closest points lie on the segments.
std::optional<dvec3> interiorSegmentOffset(const Segment& first, const Segment& second)
{
    const auto firstDirection = first.end - first.start;
    const auto secondDirection = second.end - second.start;
    const double firstLength = glm::length(firstDirection);
    const double secondLength = glm::length(secondDirection);
    if (firstLength == 0.0 || secondLength == 0.0) return std::nullopt;
    const auto firstUnit = firstDirection / firstLength;
    const auto secondUnit = secondDirection / secondLength;
    const auto normal = glm::cross(firstUnit, secondUnit);
    const double denominator = squaredLength(normal);
    // For parallel or degenerate segments an endpoint test already covers the minimum.
    if (denominator == 0.0) return std::nullopt;

    const auto offset = second.start - first.start;
    const double firstProjection = glm::dot(glm::cross(offset, secondUnit), normal);
    const double secondProjection = glm::dot(glm::cross(offset, firstUnit), normal);
    if (firstProjection < 0.0 || firstProjection > firstLength * denominator ||
        secondProjection < 0.0 || secondProjection > secondLength * denominator)
        return std::nullopt;

    const auto unitNormal = normal / std::sqrt(denominator);
    return unitNormal * glm::dot(-offset, unitNormal);
}

bool segmentsWithinRadius(const Segment& first, const Segment& second, double radius)
{
    const double radiusSquared = radius * radius;
    if (squaredLength(pointSegmentOffset(first.start, second)) <= radiusSquared ||
        squaredLength(pointSegmentOffset(first.end, second)) <= radiusSquared ||
        squaredLength(pointSegmentOffset(second.start, first)) <= radiusSquared ||
        squaredLength(pointSegmentOffset(second.end, first)) <= radiusSquared)
        return true;
    const auto offset = interiorSegmentOffset(first, second);
    return offset && squaredLength(*offset) <= radiusSquared;
}
}

bool checkSphereAgainstSphere(const Sphere& first, const Sphere& second)
{
    const auto offset = checkedPoint(first.center) - checkedPoint(second.center);
    const double radius = checkedRadius(first.radius) + checkedRadius(second.radius);
    return squaredLength(offset) <= radius * radius;
}

bool checkSphereAgainstAABB(const Sphere& sphere, const AABB& box)
{
    const auto center = checkedPoint(sphere.center);
    const auto minimum = checkedPoint(box.minimum);
    const auto maximum = checkedPoint(box.maximum);
    checkBounds(minimum, maximum);
    const double radius = checkedRadius(sphere.radius);
    return pointBoxDistanceSquared(center, minimum, maximum) <= radius * radius;
}

bool checkSphereAgainstOBB(const Sphere& sphere, const OBB& box)
{
    const auto bounds = makeBox(box);
    const auto center = toLocal(checkedPoint(sphere.center), bounds);
    const double radius = checkedRadius(sphere.radius);
    return pointBoxDistanceSquared(center, -bounds.halfExtents, bounds.halfExtents) <= radius * radius;
}

bool checkSphereAgainstCapsule(const Sphere& sphere, const Capsule& capsule)
{
    const auto center = checkedPoint(sphere.center);
    const auto segment = makeSegment(capsule);
    const double radius = checkedRadius(sphere.radius) + checkedRadius(capsule.radius);
    return squaredLength(pointSegmentOffset(center, segment)) <= radius * radius;
}

bool checkAABBAgainstAABB(const AABB& first, const AABB& second)
{
    const auto firstMin = checkedPoint(first.minimum);
    const auto firstMax = checkedPoint(first.maximum);
    const auto secondMin = checkedPoint(second.minimum);
    const auto secondMax = checkedPoint(second.maximum);
    checkBounds(firstMin, firstMax);
    checkBounds(secondMin, secondMax);
    return glm::all(glm::lessThanEqual(firstMin, secondMax)) &&
           glm::all(glm::lessThanEqual(secondMin, firstMax));
}

bool checkAABBAgainstOBB(const AABB& aabb, const OBB& obb)
{
    return boxesOverlap(makeBox(aabb), makeBox(obb));
}

bool checkAABBAgainstCapsule(const AABB& box, const Capsule& capsule)
{
    const auto minimum = checkedPoint(box.minimum);
    const auto maximum = checkedPoint(box.maximum);
    checkBounds(minimum, maximum);
    return segmentOverlapsBox(makeSegment(capsule), minimum, maximum, checkedRadius(capsule.radius));
}

bool checkOBBAgainstOBB(const OBB& first, const OBB& second)
{
    return boxesOverlap(makeBox(first), makeBox(second));
}

bool checkOBBAgainstCapsule(const OBB& box, const Capsule& capsule)
{
    const auto bounds = makeBox(box);
    const auto segment = makeSegment(capsule);
    const Segment localSegment{toLocal(segment.start, bounds), toLocal(segment.end, bounds)};
    return segmentOverlapsBox(localSegment, -bounds.halfExtents, bounds.halfExtents,
                              checkedRadius(capsule.radius));
}

bool checkCapsuleAgainstCapsule(const Capsule& first, const Capsule& second)
{
    const auto firstSegment = makeSegment(first);
    const auto secondSegment = makeSegment(second);
    const double radius = checkedRadius(first.radius) + checkedRadius(second.radius);
    return segmentsWithinRadius(firstSegment, secondSegment, radius);
}

namespace {
using Geometry = std::variant<Box, RoundedSegment>;

double uniformScale(const dvec3& scale)
{
    if (scale.x != scale.y || scale.x != scale.z)
        throw std::invalid_argument("Sphere, capsule and OBB colliders require uniform scale");
    return scale.x;
}

Box worldGeometry(const AABB& shape, const Transform&, const dvec3& position, const dvec3& scale)
{
    auto box = makeBox(shape);
    box.center = position + box.center * scale;
    box.halfExtents *= scale;
    return box;
}

Box worldGeometry(const OBB& shape, const Transform& transform, const dvec3& position, const dvec3& scale)
{
    auto box = makeBox(shape);
    const double size = uniformScale(scale);
    const auto axes = glm::mat3_cast(rotation(transform.rotation));
    box.center = position + axes * (box.center * size);
    box.axes = axes * box.axes;
    box.halfExtents *= size;
    return box;
}

RoundedSegment worldGeometry(const Sphere& shape, const Transform& transform,
                             const dvec3& position, const dvec3& scale)
{
    const double size = uniformScale(scale);
    const auto center = position + rotation(transform.rotation) * (checkedPoint(shape.center) * size);
    return {{center, center}, checkedRadius(shape.radius) * size};
}

RoundedSegment worldGeometry(const Capsule& shape, const Transform& transform,
                             const dvec3& position, const dvec3& scale)
{
    const double size = uniformScale(scale);
    const auto orientation = rotation(transform.rotation);
    const auto segment = makeSegment(shape);
    return {{position + orientation * (segment.start * size),
             position + orientation * (segment.end * size)}, checkedRadius(shape.radius) * size};
}

Geometry worldGeometry(const Collision::Shape& shape, const Transform& transform)
{
    const auto position = checkedPoint(transform.position);
    const auto scale = checkedPoint(transform.scale);
    if (glm::any(glm::lessThan(scale, dvec3(0.0))))
        throw std::invalid_argument("Collider scale must be nonnegative");
    return std::visit([&](const auto& primitive) -> Geometry {
        return worldGeometry(primitive, transform, position, scale);
    }, shape);
}

dvec3 closestSegmentOffset(const Segment& first, const Segment& second)
{
    if (first.start == first.end) return pointSegmentOffset(first.start, second);
    if (second.start == second.end) return -pointSegmentOffset(second.start, first);
    if (const auto offset = interiorSegmentOffset(first, second)) return *offset;

    // A constrained minimum on the boundary has at least one endpoint.
    const std::array<dvec3, 4> offsets{
        pointSegmentOffset(first.start, second), pointSegmentOffset(first.end, second),
        -pointSegmentOffset(second.start, first), -pointSegmentOffset(second.end, first)
    };
    return *std::min_element(offsets.begin(), offsets.end(), [](const auto& a, const auto& b) {
        return squaredLength(a) < squaredLength(b);
    });
}

dvec3 coincidentSegmentNormal(const Segment& first, const Segment& second)
{
    const auto firstDirection = first.end - first.start;
    const auto secondDirection = second.end - second.start;
    if (firstDirection != dvec3(0.0) && secondDirection != dvec3(0.0)) {
        const auto cross = glm::cross(glm::normalize(firstDirection), glm::normalize(secondDirection));
        if (squaredLength(cross) > 0.0) return glm::normalize(cross);
    }

    const auto direction = firstDirection == dvec3(0.0) ? secondDirection : firstDirection;
    if (direction == dvec3(0.0)) return {1.0, 0.0, 0.0};
    const auto axis = std::abs(direction.x) > std::abs(direction.y) ? dvec3(0, 1, 0) : dvec3(1, 0, 0);
    return glm::normalize(glm::cross(direction, axis));
}

bool query(const RoundedSegment& first, const RoundedSegment& second, Contact* contact)
{
    const double radius = first.radius + second.radius;
    const auto offset = closestSegmentOffset(first.segment, second.segment);
    const double distanceSquared = squaredLength(offset);
    if (distanceSquared > radius * radius) return false;
    if (contact) {
        const double distance = std::sqrt(distanceSquared);
        contact->depth = std::max(0.0, radius - distance);
        contact->normal = distance > 0.0 ? offset / distance :
            coincidentSegmentNormal(first.segment, second.segment);
    }
    return true;
}

// A segment through the box has no closest-point direction. Find the shallowest
// exit along the facets of the box expanded by the segment, then add the cap radius.
Contact segmentInsideBox(const Segment& segment, const dvec3& halfExtents, double radius)
{
    Contact result;
    const auto center = (segment.start + segment.end) * 0.5;
    const auto halfSegment = (segment.end - segment.start) * 0.5;
    const auto test = [&](const dvec3& axis) {
        const double projection = glm::dot(center, axis);
        const double extent = glm::dot(halfExtents, glm::abs(axis)) + std::abs(glm::dot(halfSegment, axis));
        keepShallower(result, axis, projection, std::max(0.0, extent - std::abs(projection)));
    };
    const glm::dmat3 axes(1.0);
    for (int axis = 0; axis < 3; ++axis) {
        test(axes[axis]);
        test(glm::cross(axes[axis], halfSegment));
    }
    result.depth += radius;
    return result;
}

bool query(const RoundedSegment& first, const Box& second, Contact* contact)
{
    const Segment segment{toLocal(first.segment.start, second), toLocal(first.segment.end, second)};
    if (!contact)
        return segmentOverlapsBox(segment, -second.halfExtents, second.halfExtents, first.radius);

    const auto offset = closestSegmentBoxOffset(segment, -second.halfExtents, second.halfExtents);
    const double distanceSquared = squaredLength(offset);
    if (distanceSquared > first.radius * first.radius) return false;
    if (distanceSquared > 0.0) {
        const double distance = std::sqrt(distanceSquared);
        *contact = {offset / distance, std::max(0.0, first.radius - distance)};
    } else {
        *contact = segmentInsideBox(segment, second.halfExtents, first.radius);
    }
    contact->normal = glm::normalize(second.axes * contact->normal);
    return true;
}

bool query(const Box& first, const RoundedSegment& second, Contact* contact)
{
    if (!query(second, first, contact)) return false;
    if (contact) contact->normal = -contact->normal;
    return true;
}

bool query(const Box& first, const Box& second, Contact* contact)
{
    return boxesOverlap(first, second, contact);
}

JPH::Vec3 toVector(const dvec3& point)
{
    if (glm::any(glm::greaterThan(glm::abs(point), dvec3(std::numeric_limits<float>::max()))))
        throw std::overflow_error("Collider exceeds simulation precision");
    return {static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)};
}

PhysicsBackend::ShapePose makePose(const Box& box)
{
    const auto half = toVector(box.halfExtents);
    const auto q = glm::quat_cast(box.axes);
    const JPH::Quat orientation(static_cast<float>(q.x), static_cast<float>(q.y),
                                static_cast<float>(q.z), static_cast<float>(q.w));
    JPH::ShapeRefC shape;
    if (half.ReduceMin() > 0) shape = new JPH::BoxShape(half, 0.0f);
    return {shape, toVector(box.center), orientation.Normalized()};
}

PhysicsBackend::ShapePose makePose(const RoundedSegment& rounded)
{
    const auto& segment = rounded.segment;
    const auto center = toVector((segment.start + segment.end) * 0.5);
    const auto axis = segment.end - segment.start;
    const double length = glm::length(axis);
    if (std::max(length, rounded.radius) > std::numeric_limits<float>::max())
        throw std::overflow_error("Capsule exceeds simulation precision");
    const float radius = static_cast<float>(rounded.radius);
    const float halfHeight = static_cast<float>(length * 0.5);
    if (radius == 0) return {nullptr, center, JPH::Quat::sIdentity()};
    if (halfHeight == 0) return {new JPH::SphereShape(radius), center, JPH::Quat::sIdentity()};
    const auto rotation = JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), toVector(axis / length));
    return {new JPH::CapsuleShape(halfHeight, radius), center, rotation};
}

PhysicsBackend::ShapePose shapePose(const Geometry& geometry)
{
    return std::visit([](const auto& shape) { return makePose(shape); }, geometry);
}

bool query(const Geometry& first, const Geometry& second, Contact* contact)
{
    PhysicsBackend::initialize();
    const auto a = shapePose(first);
    const auto b = shapePose(second);
    if (a.shape && b.shape) {
        const auto unit = JPH::Vec3::sReplicate(1.0f);
        const auto transformA = JPH::Mat44::sRotationTranslation(a.rotation, a.center);
        const auto transformB = JPH::Mat44::sRotationTranslation(b.rotation, b.center);
        JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> collector;
        JPH::CollideShapeSettings settings;
        JPH::CollisionDispatch::sCollideShapeVsShape(a.shape, b.shape, unit, unit, transformA, transformB,
                                                     {}, {}, settings, collector);
        if (collector.HadHit() && collector.mHit.mPenetrationDepth > settings.mCollisionTolerance &&
            !collector.mHit.mPenetrationAxis.IsNearZero()) {
            if (contact) {
                const auto normal = -collector.mHit.mPenetrationAxis.Normalized();
                contact->normal = {normal.GetX(), normal.GetY(), normal.GetZ()};
                contact->depth = collector.mHit.mPenetrationDepth;
            }
            return true;
        }
        if (!a.shape->GetWorldSpaceBounds(transformA, unit).Overlaps(b.shape->GetWorldSpaceBounds(transformB, unit)))
            return false;
    }
    // Preserve the engine's inclusive touching and zero-volume queries at the solver tolerance boundary.
    return std::visit([&](const auto& a, const auto& b) { return query(a, b, contact); }, first, second);
}
}
}

PhysicsBackend::ShapePose PhysicsBackend::makeShape(const Collision::Shape& shape, const Transform& transform)
{
    return Collisions::shapePose(Collisions::worldGeometry(shape, transform));
}

Collision::Collision(Shape shape) : shape_(shape) {}

CollisionType Collision::type() const noexcept
{
    if (std::holds_alternative<Collisions::Sphere>(shape_)) return CollisionType::Sphere;
    if (std::holds_alternative<Collisions::AABB>(shape_)) return CollisionType::AABB;
    if (std::holds_alternative<Collisions::OBB>(shape_)) return CollisionType::OBB;
    return CollisionType::Capsule;
}

bool Collision::overlaps(const Collision& other, const Transform& transform, const Transform& otherTransform) const
{
    return Collisions::query(Collisions::worldGeometry(shape_, transform),
                             Collisions::worldGeometry(other.shape_, otherTransform), nullptr);
}

std::optional<CollisionContact> Collision::contact(const Collision& other, const Transform& transform,
                                                   const Transform& otherTransform) const
{
    Collisions::Contact result;
    if (!Collisions::query(Collisions::worldGeometry(shape_, transform),
                           Collisions::worldGeometry(other.shape_, otherTransform), &result))
        return std::nullopt;
    if (result.depth > std::numeric_limits<float>::max())
        throw std::overflow_error("Collision penetration exceeds the float range");
    return CollisionContact{
        {static_cast<float>(result.normal.x), static_cast<float>(result.normal.y), static_cast<float>(result.normal.z)},
        static_cast<float>(result.depth)
    };
}
