#include "Scene.hpp"
#include "util.hpp"
#include "private/model.hpp"

#include <algorithm>
#include <atomic>
#include <functional>
#include <cmath>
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

Vector product(Vector a, Vector b)
{
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}

Transform compose(const Transform& parent, const Transform& local)
{
    const auto offset = Math::rotate(product(parent.scale, local.position), parent.rotation);
    return {Math::add(parent.position, offset), Math::compose(parent.rotation, local.rotation),
            product(parent.scale, local.scale)};
}

void requireInvertible(const Transform& pose)
{
    if (!pose.scale.x || !pose.scale.y || !pose.scale.z)
        throw std::invalid_argument("A parent transform needs nonzero scale on every axis");
}

Transform relative(const Transform& parent, const Transform& world)
{
    requireInvertible(parent);
    const auto q = Math::normalize(parent.rotation);
    const Quaternion inverse{q.w, -q.x, -q.y, -q.z};
    const Vector reciprocal{1 / parent.scale.x, 1 / parent.scale.y, 1 / parent.scale.z};
    const auto offset = Math::add(world.position, Math::multiply(parent.position, -1));
    return {product(Math::rotate(offset, inverse), reciprocal), Math::compose(inverse, world.rotation),
            product(world.scale, reciprocal)};
}
}

struct Scene::State {
    struct Node {
        Transform world;
        Transform local;
        Entity parent{};
        std::vector<Entity> children;
        std::string name;
    };

    using LocalPoses = std::unordered_map<Entity, Transform>;
    std::unordered_map<Entity, std::unique_ptr<Animator>> animators;
    std::unordered_map<Entity, Node> transforms;
    std::unordered_map<Entity, std::unique_ptr<Renderer>> meshes;
    std::unordered_map<Entity, PhysicsWorld::Link> bodies;
    // Destroy the solver first so it can detach links while the stores are live.
    PhysicsWorld world;

    Node& node(Entity id)
    {
        const auto it = transforms.find(id);
        if (it == transforms.end()) throw std::out_of_range("Unknown or destroyed entity");
        return it->second;
    }

    Transform& pose(Entity id)
    {
        return node(id).world;
    }

    PhysicsWorld::Link* link(Entity id)
    {
        const auto it = bodies.find(id);
        return it != bodies.end() && it->second.world ? &it->second : nullptr;
    }

    bool dynamic(Entity id)
    {
        const auto* body = link(id);
        return body && body->dynamic;
    }

    void checkPath(Entity id, Entity parent, bool addingDynamic)
    {
        bool dynamicAbove = false;
        for (auto ancestor = parent; ancestor != Entity{}; ancestor = node(ancestor).parent) {
            if (ancestor == id) throw std::invalid_argument("Parenting would create a cycle");
            dynamicAbove |= dynamic(ancestor);
        }
        if (!addingDynamic && !dynamicAbove) return;
        if (addingDynamic && dynamicAbove)
            throw std::invalid_argument("A dynamic body already exists above this entity");
        std::vector<Entity> pending{id};
        while (!pending.empty()) {
            const auto current = pending.back();
            pending.pop_back();
            if (dynamic(current))
                throw std::invalid_argument("Only one dynamic body is allowed per hierarchy path");
            const auto& children = node(current).children;
            pending.insert(pending.end(), children.begin(), children.end());
        }
    }

    struct Change {
        Entity id;
        Transform world;
        Transform local;
        std::function<void()> moveStatic{};
    };

    // Stage the entire edit before touching meshes, tree links or static colliders.
    std::vector<Change> plan(Entity id, Entity parent, const Transform& target,
                             const LocalPoses& animation = {})
    {
        const auto local = parent == Entity{} ? target : relative(pose(parent), target);
        std::vector<Change> changes{{id, target, local}};
        for (std::size_t i = 0; i < changes.size(); ++i) {
            const auto current = changes[i];
            (void)current.world.matrix();
            (void)current.local.matrix();
            const auto& children = node(current.id).children;
            if (!children.empty()) requireInvertible(current.world);
            if (current.id != id) {
                if (const auto* body = link(current.id)) {
                    if (body->dynamic) continue; // Jolt owns this entire branch's world frame.
                    changes[i].moveStatic = world.prepareStaticMove(body->id, current.world);
                }
            }
            for (const auto child : children) {
                const auto& n = node(child);
                if (dynamic(child))
                    changes.push_back({child, n.world, relative(current.world, n.world)});
                else {
                    const auto key = animation.find(child);
                    const auto& pose = key == animation.end() ? n.local : key->second;
                    changes.push_back({child, compose(current.world, pose), pose});
                }
            }
        }
        return changes;
    }

    void publish(Entity id, const Transform& pose)
    {
        auto& n = node(id);
        if (!n.children.empty()) {
            apply(plan(id, n.parent, pose));
            return;
        }
        n.local = n.parent == Entity{} ? pose : relative(node(n.parent).world, pose);
        writeWorld(id, pose);
    }

    void writeWorld(Entity id, const Transform& pose)
    {
        node(id).world = pose;
        const auto mesh = meshes.find(id);
        if (mesh != meshes.end()) mesh->second->transform = pose;
    }

    void apply(const std::vector<Change>& changes)
    {
        for (const auto& change : changes) {
            node(change.id).local = change.local;
            if (change.moveStatic) change.moveStatic();
            writeWorld(change.id, change.world);
        }
    }

    void detach(Entity id)
    {
        auto& n = node(id);
        if (n.parent == Entity{}) return;
        auto& siblings = node(n.parent).children;
        siblings.erase(std::find(siblings.begin(), siblings.end(), id));
        n.parent = {};
        n.local = n.world;
    }
};

Scene::Scene() : state_(std::make_unique<State>()) {}
Scene::~Scene() = default;

Entity Scene::create(const Transform& pose)
{
    (void)pose.matrix();
    const auto id = nextEntity();
    state_->transforms.emplace(id, State::Node{pose, pose, {}, {}, {}});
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
    state_->detach(id);
    for (auto child : state_->node(id).children) {
        auto& n = state_->node(child);
        n.parent = {};
        n.local = n.world;
    }
    removeBody(id);
    state_->meshes.erase(id);
    state_->animators.erase(id);
    state_->transforms.erase(id);
    return true;
}

bool Scene::destroyTree(Entity id)
{
    if (!alive(id)) return false;
    std::vector<Entity> tree{id};
    for (std::size_t i = 0; i < tree.size(); ++i) {
        const auto& children = state_->node(tree[i]).children;
        tree.insert(tree.end(), children.begin(), children.end());
    }
    for (auto it = tree.rbegin(); it != tree.rend(); ++it) destroy(*it);
    return true;
}

std::vector<Entity> Scene::query(Component required) const
{
    const auto mask = static_cast<unsigned>(required);
    if ((mask & ~15u) != 0) throw std::invalid_argument("Unknown component");
    const bool meshRequired = (mask & static_cast<unsigned>(Component::Mesh)) != 0;
    const bool bodyRequired = (mask & static_cast<unsigned>(Component::RigidBody)) != 0;
    std::vector<Entity> result;
    for (const auto& entry : state_->transforms) {
        const auto id = entry.first;
        if (meshRequired && !state_->meshes.count(id)) continue;
        if ((mask & static_cast<unsigned>(Component::Animator)) && !state_->animators.count(id)) continue;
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
    auto& n = state_->node(id);
    if (const auto* body = state_->link(id))
        state_->world.setTransform(body->id, pose);
    else
        state_->apply(state_->plan(id, n.parent, pose));
}

Entity Scene::loadModel(const std::string& filename)
{
    std::vector<Entity> created;
    try {
        auto nodes = ModelImporter::load(filename);
        created.reserve(nodes.size());
        for (auto& node : nodes) {
            const auto id = create(node.local);
            created.push_back(id);
            setName(id, node.name);
            if (created.size() > 1) setParent(id, created[node.parent], false);
            if (node.mesh) setMesh(id, std::move(*node.mesh));
        }
        if (const auto& rig = nodes.front().rig) {
            auto controller = std::unique_ptr<Animator>(new Animator(*this, created, rig));
            state_->animators.emplace(created.front(), std::move(controller));
        }
        return created.front();
    } catch (const std::exception& error) {
        for (auto it = created.rbegin(); it != created.rend(); ++it) destroy(*it);
        throw std::runtime_error("Model '" + filename + "': " + error.what());
    }
}

bool Scene::hasAnimator(Entity id) const
{
    state_->node(id);
    return state_->animators.count(id) != 0;
}

Animator& Scene::animator(Entity id)
{
    if (!hasAnimator(id)) throw std::logic_error("Entity has no animator");
    return *state_->animators.at(id);
}

void Scene::applyAnimation(Entity root, const std::vector<Entity>& nodes,
                           const std::vector<std::size_t>& targets, const std::vector<Transform>& poses)
{
    // One hierarchy traversal for the whole pose. Dynamic descendants remain solver-owned.
    State::LocalPoses locals;
    for (const auto i : targets) locals.emplace(nodes.at(i), poses.at(i));
    auto& n = state_->node(root);
    state_->apply(state_->plan(root, n.parent, n.world, locals));
}

void Scene::updateAnimations(float seconds)
{
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("Animation delta must be finite and nonnegative");
    for (auto& entry : state_->animators) entry.second->update(seconds);
    for (auto& entry : state_->animators) entry.second->refreshSkin();
}

const std::string& Scene::name(Entity id) const
{
    return state_->node(id).name;
}

void Scene::setName(Entity id, const std::string& name)
{
    state_->node(id).name = name;
}

Entity Scene::findChild(Entity id, const std::string& label, bool recursive) const
{
    auto pending = children(id);
    for (std::size_t i = 0; i < pending.size(); ++i) {
        const auto& node = state_->node(pending[i]);
        if (node.name == label) return pending[i];
        if (recursive) pending.insert(pending.end(), node.children.begin(), node.children.end());
    }
    return {};
}

Entity Scene::parent(Entity id) const
{
    return state_->node(id).parent;
}

std::vector<Entity> Scene::children(Entity id) const
{
    return state_->node(id).children;
}

const Transform& Scene::localTransform(Entity id) const
{
    return state_->node(id).local;
}

void Scene::setLocalTransform(Entity id, const Transform& pose)
{
    const auto p = parent(id);
    setTransform(id, p == Entity{} ? pose : compose(transform(p), pose));
}

void Scene::setParent(Entity id, Entity parent, bool keepWorld)
{
    auto& n = state_->node(id);
    if (n.parent == parent) return;
    state_->checkPath(id, parent, false);
    if (parent != Entity{}) {
        auto& p = state_->node(parent);
        requireInvertible(p.world);
        p.children.reserve(p.children.size() + 1);
    }
    if (keepWorld || state_->dynamic(id)) {
        const auto local = parent == Entity{} ? n.world : relative(transform(parent), n.world);
        (void)local.matrix();
        state_->detach(id);
        n.local = local;
    } else {
        const auto local = n.local;
        setTransform(id, parent == Entity{} ? local : compose(transform(parent), local));
        state_->detach(id);
        n.local = local;
    }
    n.parent = parent;
    if (parent != Entity{}) state_->node(parent).children.push_back(id);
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
    return *slot;
}

bool Scene::removeMesh(Entity id)
{
    state_->pose(id);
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
        auto* state = state_.get();
        if (body.mass() > 0) state->checkPath(id, parent(id), true);
        link.validate = [state, id](const PhysicsObject& replacement) {
            const auto parent = state->node(id).parent;
            if (replacement.mass() > 0 && !state->dynamic(id))
                state->checkPath(id, parent, true);
            (void)state->plan(id, parent, replacement.transform);
        };
        link.publish = [state, id](const Transform& pose) {
            state->publish(id, pose);
        };
        const auto handle = state->world.addBody(body, gravityFactor);
        state->world.linkBody(handle, link);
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
    updateAnimations(seconds);
}
