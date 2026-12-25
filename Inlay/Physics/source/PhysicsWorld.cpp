#include "PhysicsWorld.hpp"
#include "PhysicsBackend.hpp"

#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterMask.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace {
// Registration belongs to the DLL. Independent worlds share it.
class Runtime {
public:
    Runtime()
    {
        JPH::RegisterDefaultAllocator();
        factory_ = std::make_unique<JPH::Factory>();
        JPH::Factory::sInstance = factory_.get();
        JPH::RegisterTypes();
    }

    ~Runtime()
    {
        JPH::UnregisterTypes();
        JPH::Factory::sInstance = nullptr;
    }

private:
    std::unique_ptr<JPH::Factory> factory_;
};

JPH::Vec3 checkedCenter(Vector position, JPH::Vec3 offset)
{
    const auto center = JPH::Vec3(position.x, position.y, position.z) + offset;
    if (!std::isfinite(center.GetX()) || !std::isfinite(center.GetY()) || !std::isfinite(center.GetZ()))
        throw std::invalid_argument("Body center must be finite");
    return center;
}

JPH::Vec3 checkedVelocity(Vector value)
{
    const JPH::Vec3 velocity(value.x, value.y, value.z);
    // The solver squares the speed before clamping to its velocity limit.
    if (!std::isfinite(velocity.LengthSq()))
        throw std::invalid_argument("Body velocity exceeds simulation precision");
    return velocity;
}

Vector toVector(JPH::Vec3 value)
{
    return {value.GetX(), value.GetY(), value.GetZ()};
}

float checkedFriction(float friction)
{
    if (!std::isfinite(friction) || friction < 0)
        throw std::invalid_argument("Friction must be finite and nonnegative");
    return friction;
}

JPH::EAllowedDOFs allowedMotion(const PhysicsObject& object)
{
    using Axis = JPH::EAllowedDOFs;
    auto axes = Axis::TranslationX | Axis::TranslationY | Axis::TranslationZ;
    if (object.collider.type() == CollisionType::AABB) return axes;
    if (!object.lockRotationX) axes = axes | Axis::RotationX;
    if (!object.lockRotationY) axes = axes | Axis::RotationY;
    if (!object.lockRotationZ) axes = axes | Axis::RotationZ;
    return axes;
}

constexpr unsigned staticGroup = 1;
constexpr unsigned dynamicGroup = 2;
constexpr unsigned bodyLimit = 1024;
}

struct PhysicsWorld::State {
    struct Entry {
        PhysicsObject object;
        JPH::Vec3 centerOffset;
        JPH::Quat initialRotation;
        JPH::BodyID handle;
        float gravityFactor;
        Link* link = nullptr;
    };

    JPH::BroadPhaseLayerInterfaceMask layers{2};
    JPH::ObjectVsBroadPhaseLayerFilterMask broadFilter{layers};
    JPH::ObjectLayerPairFilterMask pairFilter;
    JPH::TempAllocatorMalloc scratch;
    JPH::JobSystemSingleThreaded jobs{2048};
    JPH::PhysicsSystem system;
    std::unordered_map<BodyId, Entry> bodies;
    BodyId nextId = 1;

    State()
    {
        layers.ConfigureLayer(JPH::BroadPhaseLayer(0), staticGroup, 0);
        layers.ConfigureLayer(JPH::BroadPhaseLayer(1), dynamicGroup, 0);
        // A spare slot allows replacement to succeed before we retire the old body.
        system.Init(bodyLimit + 1, 0, 4096, 4096, layers, broadFilter, pairFilter);
        system.SetGravity({0, -9.81f, 0});
        system.SetCombineFriction([](const JPH::Body& first, const JPH::SubShapeID&,
                                     const JPH::Body& second, const JPH::SubShapeID&) {
            const double product = static_cast<double>(first.GetFriction()) * second.GetFriction();
            return static_cast<float>(std::sqrt(product));
        });
        system.SetCombineRestitution([](const JPH::Body& first, const JPH::SubShapeID&,
                                        const JPH::Body& second, const JPH::SubShapeID&) {
            return std::min(first.GetRestitution(), second.GetRestitution());
        });
    }

    const Entry& lookup(BodyId id) const
    {
        const auto it = bodies.find(id);
        if (it == bodies.end()) throw std::out_of_range("Unknown physics body ID");
        return it->second;
    }

    // The owning thread reads snapshots only outside the synchronous solver update.
    const JPH::Body& nativeBody(const Entry& entry) const
    {
        const auto* body = system.GetBodyLockInterfaceNoLock().TryGetBody(entry.handle);
        if (!body) throw std::logic_error("Physics body lost its simulation handle");
        return *body;
    }

    Transform pose(const Entry& entry, const JPH::Body& body) const
    {
        const auto center = body.GetPosition();
        const auto rotation = body.GetRotation();

        // Remove the shape's local orientation before rotating the original offset and axes.
        const auto delta = rotation * entry.initialRotation.Conjugated();
        auto result = entry.object.transform;
        result.position = toVector(center - delta * entry.centerOffset);
        if (entry.object.collider.type() != CollisionType::AABB) {
            const auto& q = entry.object.transform.rotation;
            const glm::dquat spin(delta.GetW(), delta.GetX(), delta.GetY(), delta.GetZ());
            const glm::quat orientation = glm::normalize(spin * glm::dquat(q.w, q.x, q.y, q.z));
            result.rotation = {orientation.w, orientation.x, orientation.y, orientation.z};
        }
        return result;
    }

    const Entry& dynamicBody(BodyId id) const
    {
        const auto& entry = lookup(id);
        if (entry.object.mass() == 0) throw std::invalid_argument("Cannot move a static body");
        return entry;
    }
};

PhysicsWorld::PhysicsWorld()
{
    static Runtime runtime;
    state_ = std::make_unique<State>();
}

PhysicsWorld::~PhysicsWorld()
{
    clear();
}

void PhysicsWorld::clear() noexcept
{
    while (!state_->bodies.empty()) removeBody(state_->bodies.begin()->first);
}

PhysicsWorld::BodyId PhysicsWorld::addBody(const PhysicsObject& object, float gravityFactor)
{
    if (state_->bodies.size() >= bodyLimit) throw std::length_error("Physics world is full");
    return createBody(object, gravityFactor);
}

PhysicsWorld::BodyId PhysicsWorld::createBody(const PhysicsObject& object, float gravityFactor)
{
    if (!std::isfinite(gravityFactor * 9.81f))
        throw std::invalid_argument("Body gravity exceeds simulation precision");
    const auto pose = PhysicsBackend::makeShape(object.collider.shape_, object.transform);
    if (!pose.shape) throw std::invalid_argument("Simulated bodies need positive radius or box extents");

    const bool moving = object.mass() > 0;
    const auto layer = moving ? JPH::ObjectLayerPairFilterMask::sGetObjectLayer(dynamicGroup) :
                               JPH::ObjectLayerPairFilterMask::sGetObjectLayer(staticGroup, dynamicGroup);
    const auto motion = moving ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static;
    const auto center = checkedCenter(object.transform.position, pose.centerOffset);
    JPH::BodyCreationSettings settings(pose.shape, center, pose.rotation, motion, layer);
    settings.mRestitution = object.restitution();
    settings.mFriction = checkedFriction(object.friction);
    JPH::Vec3 velocity = JPH::Vec3::sZero();
    JPH::Vec3 spin = JPH::Vec3::sZero();
    if (moving) {
        if (object.inverseMass() > std::numeric_limits<float>::max())
            throw std::invalid_argument("Body inverse mass exceeds simulation precision");
        settings.mGravityFactor = gravityFactor;
        velocity = checkedVelocity(object.velocity);
        settings.mLinearDamping = 0;
        settings.mAllowedDOFs = allowedMotion(object);
        spin = checkedVelocity(object.angularVelocity);
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = object.mass();
        // These primitives have diagonal inertia in the shape's local axes.
        const auto properties = settings.GetMassProperties();
        for (int axis = 0; axis < 3; ++axis) {
            const float inertia = properties.mInertia(axis, axis);
            if (!(inertia > 0) || !std::isfinite(inertia) || !std::isfinite(1.0f / inertia))
                throw std::invalid_argument("Body inertia exceeds simulation precision");
        }
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
        settings.mMassPropertiesOverride = properties;
    }

    const BodyId id = state_->nextId++;
    State::Entry record{object, pose.centerOffset, pose.rotation, {}, gravityFactor};
    auto& entry = state_->bodies.emplace(id, std::move(record)).first->second;
    const auto activation = moving ? JPH::EActivation::Activate : JPH::EActivation::DontActivate;
    auto& bodies = state_->system.GetBodyInterface();
    entry.handle = bodies.CreateAndAddBody(settings, activation);
    if (entry.handle.IsInvalid()) {
        state_->bodies.erase(id);
        throw std::runtime_error("Could not create physics body");
    }
    // Jolt's creation path assumes velocities are already limited. Its setter
    // applies both the body locks and the same speed limits as later changes.
    if (moving && (velocity != JPH::Vec3::sZero() || spin != JPH::Vec3::sZero()))
        bodies.SetLinearAndAngularVelocity(entry.handle, velocity, spin);
    return id;
}

void PhysicsWorld::linkBody(BodyId id, Link& link)
{
    auto& entry = state_->bodies.at(id);
    entry.link = &link;
    link.world = this;
    link.id = id;
    link.dynamic = entry.object.mass() > 0;
}

std::function<void()> PhysicsWorld::prepareStaticMove(BodyId id, const Transform& pose)
{
    auto& entry = state_->bodies.at(id);
    const auto shape = PhysicsBackend::makeShape(entry.object.collider.shape_, pose);
    if (!shape.shape) throw std::invalid_argument("Hierarchy collapses a collider");
    const auto center = checkedCenter(pose.position, shape.centerOffset);
    return [this, &entry, pose, shape, center] {
        auto& bodies = state_->system.GetBodyInterface();
        const auto activation = JPH::EActivation::DontActivate;
        if (entry.object.transform.scale.toGlm() != pose.scale.toGlm())
            bodies.SetShape(entry.handle, shape.shape, false, activation);
        bodies.SetPositionAndRotation(entry.handle, center, shape.rotation, activation);
        entry.object.transform = pose;
        entry.centerOffset = shape.centerOffset;
        entry.initialRotation = shape.rotation;
    };
}

void PhysicsWorld::replaceBody(BodyId id, const PhysicsObject& object, float gravityFactor)
{
    auto& entry = state_->bodies.at(id);
    if (entry.link) entry.link->validate(object);
    const auto replacement = createBody(object, gravityFactor);
    auto* link = entry.link;
    entry.link = nullptr;
    std::swap(entry, state_->bodies.at(replacement));
    removeBody(replacement);
    if (link) {
        linkBody(id, *link);
        link->publish(object.transform);
    }
}

void PhysicsWorld::setTransform(BodyId id, const Transform& transform)
{
    auto snapshot = body(id);
    snapshot.transform = transform;
    replaceBody(id, snapshot, state_->lookup(id).gravityFactor);
}

bool PhysicsWorld::removeBody(BodyId id)
{
    const auto it = state_->bodies.find(id);
    if (it == state_->bodies.end()) return false;
    auto& bodies = state_->system.GetBodyInterface();
    if (it->second.link) *it->second.link = {};
    bodies.RemoveBody(it->second.handle);
    bodies.DestroyBody(it->second.handle);
    state_->bodies.erase(it);
    return true;
}

PhysicsObject PhysicsWorld::body(BodyId id) const
{
    const auto& entry = state_->lookup(id);
    const auto& body = state_->nativeBody(entry);
    auto result = entry.object;
    result.transform = state_->pose(entry, body);
    result.velocity = toVector(body.GetLinearVelocity());
    result.angularVelocity = toVector(body.GetAngularVelocity());
    result.friction = body.GetFriction();
    return result;
}

void PhysicsWorld::setVelocity(BodyId id, Vector velocity)
{
    const auto& entry = state_->dynamicBody(id);
    state_->system.GetBodyInterface().SetLinearVelocity(entry.handle, checkedVelocity(velocity));
}

void PhysicsWorld::setAngularVelocity(BodyId id, Vector angularVelocity)
{
    const auto& entry = state_->dynamicBody(id);
    state_->system.GetBodyInterface().SetAngularVelocity(entry.handle, checkedVelocity(angularVelocity));
}

void PhysicsWorld::setFriction(BodyId id, float friction)
{
    const auto& entry = state_->lookup(id);
    state_->system.GetBodyInterface().SetFriction(entry.handle, checkedFriction(friction));
}

void PhysicsWorld::resetBody(BodyId id, Vector position, Vector velocity)
{
    const auto& entry = state_->dynamicBody(id);
    const auto speed = checkedVelocity(velocity);
    auto& bodies = state_->system.GetBodyInterface();
    bodies.SetPositionAndRotation(entry.handle, checkedCenter(position, entry.centerOffset),
                                  entry.initialRotation, JPH::EActivation::Activate);
    bodies.SetAngularVelocity(entry.handle, JPH::Vec3::sZero());
    bodies.SetLinearVelocity(entry.handle, speed);
    if (entry.link) entry.link->publish(state_->pose(entry, state_->nativeBody(entry)));
}

void PhysicsWorld::step(float seconds)
{
    if (!(seconds >= 0 && seconds <= 1)) throw std::invalid_argument("Physics step must be in [0,1] seconds");
    if (seconds == 0) return;
    const int steps = std::max(1, static_cast<int>(std::ceil(seconds * 120)));
    const auto error = state_->system.Update(seconds, steps, &state_->scratch, &state_->jobs);
    for (const auto& pair : state_->bodies) {
        const auto& entry = pair.second;
        if (entry.link && entry.link->dynamic)
            entry.link->publish(state_->pose(entry, state_->nativeBody(entry)));
    }
    if (error != JPH::EPhysicsUpdateError::None)
        throw std::runtime_error("Physics simulation exceeded contact or body pair capacity");
}

bool PhysicsWorld::hadContact(BodyId first, BodyId second) const
{
    return state_->system.WereBodiesInContact(state_->lookup(first).handle, state_->lookup(second).handle);
}
