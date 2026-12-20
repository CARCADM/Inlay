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
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace {
// Registration belongs to the DLL. Pair queries and independent worlds share it.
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

JPH::Vec3 checkedVector(Vector value)
{
    if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z))
        throw std::invalid_argument("Body position and velocity must be finite");
    return {value.x, value.y, value.z};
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

void PhysicsBackend::initialize()
{
    static Runtime runtime;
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

    Transform pose(const Entry& entry) const
    {
        JPH::RVec3 center;
        JPH::Quat rotation;
        system.GetBodyInterface().GetPositionAndRotation(entry.handle, center, rotation);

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
    PhysicsBackend::initialize();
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
    if (!std::isfinite(gravityFactor)) throw std::invalid_argument("Gravity factor must be finite");
    const auto pose = PhysicsBackend::makeShape(object.collider.shape_, object.transform);
    if (!pose.shape) throw std::invalid_argument("Simulated bodies need positive radius or box extents");

    const bool moving = object.mass() > 0;
    const auto layer = moving ? JPH::ObjectLayerPairFilterMask::sGetObjectLayer(dynamicGroup) :
                               JPH::ObjectLayerPairFilterMask::sGetObjectLayer(staticGroup, dynamicGroup);
    const auto motion = moving ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static;
    JPH::BodyCreationSettings settings(pose.shape, pose.center, pose.rotation, motion, layer);
    settings.mRestitution = object.restitution();
    settings.mFriction = checkedFriction(object.friction);
    if (moving) {
        settings.mGravityFactor = gravityFactor;
        settings.mLinearVelocity = checkedVector(object.velocity);
        settings.mLinearDamping = 0;
        settings.mAllowedDOFs = allowedMotion(object);
        settings.mAngularVelocity = checkedVector(object.angularVelocity);
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = object.mass();
    }

    // Keep the engine transform origin even when the collider has an offset center.
    const auto offset = pose.center - checkedVector(object.transform.position);
    const BodyId id = state_->nextId++;
    State::Entry record{object, offset, pose.rotation, {}, gravityFactor};
    auto& entry = state_->bodies.emplace(id, std::move(record)).first->second;
    const auto activation = moving ? JPH::EActivation::Activate : JPH::EActivation::DontActivate;
    entry.handle = state_->system.GetBodyInterface().CreateAndAddBody(settings, activation);
    if (entry.handle.IsInvalid()) {
        state_->bodies.erase(id);
        throw std::runtime_error("Could not create physics body");
    }
    return id;
}

void PhysicsWorld::linkBody(BodyId id, Link& link, Transform& output)
{
    auto& entry = state_->bodies.at(id);
    entry.link = &link;
    link = {this, id, &output};
    output = entry.object.transform;
}

void PhysicsWorld::replaceBody(BodyId id, const PhysicsObject& object, float gravityFactor)
{
    auto& entry = state_->bodies.at(id);
    const auto replacement = createBody(object, gravityFactor);
    auto* link = entry.link;
    entry.link = nullptr;
    std::swap(entry, state_->bodies.at(replacement));
    removeBody(replacement);
    if (link) linkBody(id, *link, *link->output);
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
    const auto& bodies = state_->system.GetBodyInterface();
    auto result = entry.object;
    result.transform = state_->pose(entry);
    result.velocity = toVector(bodies.GetLinearVelocity(entry.handle));
    result.angularVelocity = toVector(bodies.GetAngularVelocity(entry.handle));
    result.friction = bodies.GetFriction(entry.handle);
    return result;
}

void PhysicsWorld::setVelocity(BodyId id, Vector velocity)
{
    const auto& entry = state_->dynamicBody(id);
    state_->system.GetBodyInterface().SetLinearVelocity(entry.handle, checkedVector(velocity));
}

void PhysicsWorld::setAngularVelocity(BodyId id, Vector angularVelocity)
{
    const auto& entry = state_->dynamicBody(id);
    state_->system.GetBodyInterface().SetAngularVelocity(entry.handle, checkedVector(angularVelocity));
}

void PhysicsWorld::setFriction(BodyId id, float friction)
{
    const auto& entry = state_->lookup(id);
    state_->system.GetBodyInterface().SetFriction(entry.handle, checkedFriction(friction));
}

void PhysicsWorld::resetBody(BodyId id, Vector position, Vector velocity)
{
    const auto& entry = state_->dynamicBody(id);
    const auto speed = checkedVector(velocity);
    auto& bodies = state_->system.GetBodyInterface();
    bodies.SetPositionAndRotation(entry.handle, checkedVector(position) + entry.centerOffset,
                                  entry.initialRotation, JPH::EActivation::Activate);
    bodies.SetAngularVelocity(entry.handle, JPH::Vec3::sZero());
    bodies.SetLinearVelocity(entry.handle, speed);
    if (entry.link) *entry.link->output = state_->pose(entry);
}

void PhysicsWorld::step(float seconds)
{
    if (!(seconds >= 0 && seconds <= 1)) throw std::invalid_argument("Physics step must be in [0,1] seconds");
    if (seconds == 0) return;
    const int steps = std::max(1, static_cast<int>(std::ceil(seconds * 120)));
    const auto error = state_->system.Update(seconds, steps, &state_->scratch, &state_->jobs);
    for (const auto& pair : state_->bodies) {
        const auto& entry = pair.second;
        if (entry.link) *entry.link->output = state_->pose(entry);
    }
    if (error != JPH::EPhysicsUpdateError::None)
        throw std::runtime_error("Physics simulation exceeded contact or body pair capacity");
}

bool PhysicsWorld::hadContact(BodyId first, BodyId second) const
{
    return state_->system.WereBodiesInContact(state_->lookup(first).handle, state_->lookup(second).handle);
}
