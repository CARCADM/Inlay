#include "Scene.hpp"

#include <algorithm>
#include <atomic>
#include <functional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace {
// Negative IDs share the Lua integer namespace with positive standalone meshes.
// Allocate across scenes so an ID from a discarded scene cannot alias a new entity.
Entity nextEntity()
{
    static std::atomic<std::int64_t> next{-1};
    const auto id = next.fetch_sub(1);
    if (id >= 0) throw std::overflow_error("Entity IDs exhausted");
    return static_cast<Entity>(id);
}
}

struct Scene::State {
    std::unordered_map<Entity, Transform> transforms;
    std::unordered_map<Entity, std::unique_ptr<Renderer>> meshes;
    std::unordered_map<Entity, PhysicsWorld::Link> bodies;
    // Destroy the solver first so it can detach links while the stores are live.
    PhysicsWorld world;

    Transform& pose(Entity id)
    {
        const auto it = transforms.find(id);
        if (it == transforms.end()) throw std::out_of_range("Unknown or destroyed entity");
        return it->second;
    }

    PhysicsWorld::Link* link(Entity id)
    {
        const auto it = bodies.find(id);
        return it != bodies.end() && it->second.world ? &it->second : nullptr;
    }
};

Scene::Scene() : state_(std::make_unique<State>()) {}
Scene::~Scene() = default;

Entity Scene::create(const Transform& pose)
{
    (void)pose.matrix();
    const auto id = nextEntity();
    state_->transforms.emplace(id, pose);
    return id;
}

Entity Scene::create(Renderer renderer)
{
    const auto id = create(renderer.transform);
    try {
        setMesh(id, std::move(renderer));
    } catch (...) {
        destroy(id);
        throw;
    }
    return id;
}

bool Scene::alive(Entity id) const noexcept
{
    return state_->transforms.count(id) != 0;
}

bool Scene::destroy(Entity id)
{
    if (!alive(id)) return false;
    removeBody(id);
    state_->meshes.erase(id);
    state_->transforms.erase(id);
    return true;
}

std::vector<Entity> Scene::query(Component required) const
{
    const auto mask = static_cast<unsigned>(required);
    if ((mask & ~7u) != 0) throw std::invalid_argument("Unknown component");
    const bool meshRequired = (mask & static_cast<unsigned>(Component::Mesh)) != 0;
    const bool bodyRequired = (mask & static_cast<unsigned>(Component::RigidBody)) != 0;
    std::vector<Entity> result;
    for (const auto& entry : state_->transforms) {
        const auto id = entry.first;
        if (meshRequired && !state_->meshes.count(id)) continue;
        if (bodyRequired && !state_->link(id)) continue;
        result.push_back(id);
    }
    std::sort(result.begin(), result.end(), std::greater<Entity>());
    return result;
}

const Transform& Scene::transform(Entity id) const
{
    return state_->pose(id);
}

void Scene::setTransform(Entity id, const Transform& pose)
{
    auto& current = state_->pose(id);
    (void)pose.matrix();
    if (const auto* link = state_->link(id)) {
        state_->world.setTransform(link->id, pose);
        return;
    }
    current = pose;
    const auto mesh = state_->meshes.find(id);
    if (mesh != state_->meshes.end()) mesh->second->transform = pose;
}

bool Scene::hasMesh(Entity id) const
{
    state_->pose(id);
    return state_->meshes.count(id) != 0;
}

Renderer& Scene::mesh(Entity id)
{
    const auto it = state_->meshes.find(id);
    if (it == state_->meshes.end()) throw std::logic_error("Entity has no mesh");
    return *it->second;
}

Renderer& Scene::setMesh(Entity id, Renderer renderer)
{
    renderer.transform = state_->pose(id);
    auto pending = std::make_unique<Renderer>(std::move(renderer));
    Renderer::RegisterRenderable(*pending);
    auto& slot = state_->meshes[id];
    slot.swap(pending);
    if (auto* link = state_->link(id)) link->mirror = &slot->transform;
    return *slot;
}

bool Scene::removeMesh(Entity id)
{
    state_->pose(id);
    if (auto* link = state_->link(id)) link->mirror = nullptr;
    return state_->meshes.erase(id) != 0;
}

void Scene::setVisible(Entity id, bool visible)
{
    if (visible) Renderer::RegisterRenderable(mesh(id));
    else Renderer::RemoveRenderable(mesh(id));
}

bool Scene::hasBody(Entity id) const
{
    state_->pose(id);
    return state_->link(id) != nullptr;
}

PhysicsWorld::BodyId Scene::bodyId(Entity id) const
{
    const auto* link = state_->link(id);
    if (!link) throw std::logic_error("Entity has no rigid body");
    return link->id;
}

PhysicsWorld::BodyId Scene::setBody(Entity id, PhysicsObject body, float gravityFactor)
{
    auto& pose = state_->pose(id);
    body.transform = pose;
    auto& link = state_->bodies[id];
    if (link.world) {
        state_->world.replaceBody(link.id, body, gravityFactor);
    } else {
        const auto handle = state_->world.addBody(body, gravityFactor);
        const auto mesh = state_->meshes.find(id);
        if (mesh != state_->meshes.end()) link.mirror = &mesh->second->transform;
        state_->world.linkBody(handle, link, pose);
    }
    return link.id;
}

bool Scene::removeBody(Entity id)
{
    state_->pose(id);
    const auto* link = state_->link(id);
    const bool removed = link && state_->world.removeBody(link->id);
    state_->bodies.erase(id);
    return removed;
}

PhysicsWorld& Scene::physics() noexcept
{
    return state_->world;
}

void Scene::step(float seconds)
{
    state_->world.step(seconds);
}
