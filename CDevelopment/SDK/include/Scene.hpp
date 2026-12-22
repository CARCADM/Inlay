#pragma once

#include "PhysicsWorld.hpp"
#include "engine_export.hpp"
#include "renderer.hpp"

#include <cstdint>
#include <memory>
#include <vector>

/** @brief Non-owning ID. Zero is invalid. Destroying an entity permanently retires its ID. */
enum class Entity : std::int64_t {};

/** @brief Combine required components with | when querying a scene. */
enum class Component : unsigned { Transform = 1, Mesh = 2, RigidBody = 4 };

constexpr Component operator|(Component a, Component b) noexcept
{
    return static_cast<Component>(static_cast<unsigned>(a) | static_cast<unsigned>(b));
}

/** @brief Main-thread component registry and simulation. Every entity has a transform.
 *  Destroy the scene before its last window. Access to a missing entity or component throws
 *  unless documented otherwise. Visible meshes join the shared draw buffer automatically. */
class Scene {
public:
    ENGINE_API Scene();
    ENGINE_API ~Scene();
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    /** @brief Create an entity with just a world-space transform. */
    [[nodiscard]] ENGINE_API Entity create(const Transform& pose = {});
    /** @brief Create a visible entity using the supplied renderer's transform. */
    [[nodiscard]] ENGINE_API Entity create(Renderer mesh);
    /** @brief Release all components. Return false for a stale or foreign ID. */
    ENGINE_API bool destroy(Entity id);
    /** @brief Test whether this scene owns a live ID. */
    [[nodiscard]] ENGINE_API bool alive(Entity id) const noexcept;
    /** @brief Snapshot matching IDs in creation order. Check alive() after destructive edits. */
    [[nodiscard]] ENGINE_API std::vector<Entity> query(Component required = Component::Transform) const;

    /** @brief Current world pose, borrowed until destruction of the entity. */
    [[nodiscard]] ENGINE_API const Transform& transform(Entity id) const;
    /** @brief Apply a pose to all components. Rebuild a collider while retaining motion. */
    ENGINE_API void setTransform(Entity id, const Transform& pose);

    /** @brief True when a mesh is attached, including hidden meshes. */
    [[nodiscard]] ENGINE_API bool hasMesh(Entity id) const;
    /** @brief Add or replace a visible mesh at the entity pose. Requires a current window. */
    ENGINE_API Renderer& setMesh(Entity id, Renderer mesh);
    /** @brief Detach and release a mesh. Return false if absent. */
    ENGINE_API bool removeMesh(Entity id);
    /** @brief Borrow until removal, replacement or destruction. Keep the renderer in place.
     *  Use setTransform for movement. Direct renderer pose edits affect only drawing. */
    [[nodiscard]] ENGINE_API Renderer& mesh(Entity id);
    /** @brief Show or hide the mesh independently of simulation. */
    ENGINE_API void setVisible(Entity id, bool visible);

    /** @brief True when the entity participates in this scene's simulation. */
    [[nodiscard]] ENGINE_API bool hasBody(Entity id) const;
    /** @brief Attach or replace a rigid body. The entity pose overrides body.transform.
     *  Returns the simulation ID, preserved on replacement. */
    ENGINE_API PhysicsWorld::BodyId setBody(Entity id, PhysicsObject body, float gravityFactor = 1);
    /** @brief Remove the body and keep the last pose. Return false if absent. */
    ENGINE_API bool removeBody(Entity id);
    /** @brief Borrow the simulation ID until removal or destruction. */
    [[nodiscard]] ENGINE_API PhysicsWorld::BodyId bodyId(Entity id) const;
    /** @brief Borrow this scene's world for solver commands and standalone bodies. */
    [[nodiscard]] ENGINE_API PhysicsWorld& physics() noexcept;
    /** @brief Advance once in seconds and publish simulated transforms before drawing. */
    ENGINE_API void step(float seconds);

private:
    struct State;
    std::unique_ptr<State> state_;
};
