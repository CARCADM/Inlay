#include "GameObject.hpp"

#include <stdexcept>
#include <utility>

GameObject::GameObject(Renderer mesh) : mesh_(std::move(mesh))
{
    setVisible(true);
}

GameObject::GameObject(PhysicsWorld& world, const PhysicsObject& body, float gravityFactor)
{
    setPhysicsObject(world, body, gravityFactor);
}

GameObject::GameObject(PhysicsWorld& world, Renderer mesh, const PhysicsObject& body, float gravityFactor)
    : GameObject(std::move(mesh))
{
    setPhysicsObject(world, body, gravityFactor);
}

GameObject::~GameObject()
{
    removePhysics();
}

Renderer& GameObject::renderable()
{
    if (!mesh_) throw std::logic_error("GameObject has no renderable");
    return *mesh_;
}

void GameObject::setVisible(bool visible)
{
    if (visible) Renderer::RegisterRenderable(renderable());
    else Renderer::RemoveRenderable(renderable());
}

void GameObject::setTransform(const Transform& transform)
{
    if (hasPhysics()) link_.world->setTransform(link_.id, transform);
    else if (mesh_) mesh_->transform = transform;
    else pose_ = transform;
}

PhysicsWorld& GameObject::physicsWorld() const
{
    if (!hasPhysics()) throw std::logic_error("GameObject has no physics body");
    return *link_.world;
}

PhysicsWorld::BodyId GameObject::bodyId() const
{
    if (!hasPhysics()) throw std::logic_error("GameObject has no physics body");
    return link_.id;
}

void GameObject::setPhysicsObject(PhysicsWorld& world, const PhysicsObject& body, float gravityFactor)
{
    if (link_.world == &world) {
        world.replaceBody(link_.id, body, gravityFactor);
        return;
    }
    const auto id = world.addBody(body, gravityFactor);
    removePhysics();
    world.linkBody(id, link_, mesh_ ? mesh_->transform : pose_);
}

void GameObject::removePhysics()
{
    if (hasPhysics()) link_.world->removeBody(link_.id);
}

bool GameObject::hadContact(const GameObject& other) const
{
    auto& world = physicsWorld();
    if (&world != &other.physicsWorld()) throw std::invalid_argument("Objects belong to different worlds");
    return world.hadContact(bodyId(), other.bodyId());
}
