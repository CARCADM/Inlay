#pragma once

#include "PhysicsWorld.hpp"
#include "engine_export.hpp"
#include "renderer.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/** @brief Non-owning ID. Zero is invalid. Destroying an entity permanently retires its ID. */
enum class Entity : std::int64_t {};

/** @brief Combine required components with | when querying a scene. */
enum class Component : unsigned { Transform = 1, Mesh = 2, RigidBody = 4, Animator = 8 };

constexpr Component operator|(Component a, Component b) noexcept
{
    return static_cast<Component>(static_cast<unsigned>(a) | static_cast<unsigned>(b));
}

class Scene;
struct ModelRig;

/** @brief Per-instance animation controller borrowed from a model root on the main thread.
 *  Times are in seconds. Clip names are case sensitive. Unknown clips throw. */
class Animator {
public:
    ENGINE_API ~Animator();
    Animator(const Animator&) = delete;
    Animator& operator=(const Animator&) = delete;

    /** @brief Imported names in file order. A pose-only skin has no clips. */
    [[nodiscard]] ENGINE_API std::vector<std::string> clips() const;
    /** @brief Start or restart a clip at zero. */
    ENGINE_API void play(const std::string& name);
    /** @brief Blend into a new clip over nonnegative real seconds. Zero switches immediately. */
    ENGINE_API void crossFade(const std::string& name, float seconds);
    /** @brief Freeze the playhead and any transition. */
    ENGINE_API void pause() noexcept;
    /** @brief Continue the selected clip. Throws before play or after stop. */
    ENGINE_API void resume();
    /** @brief Clear playback and restore the imported pose on animated nodes. */
    ENGINE_API void stop();
    /** @brief Sample the active clip immediately, clamping to its duration and ending a fade. */
    ENGINE_API void seek(float seconds);
    /** @brief Nonnegative playback multiplier. Defaults to one. */
    ENGINE_API void setSpeed(float speed);
    /** @brief Repeat at the end (default) or hold the last pose. */
    ENGINE_API void setLooping(bool enabled) noexcept;
    /** @brief Active clip or an empty string. */
    [[nodiscard]] ENGINE_API std::string current() const;
    /** @brief Current clip time, zero when stopped. */
    [[nodiscard]] ENGINE_API float time() const noexcept;
    /** @brief Current clip length, zero when stopped. */
    [[nodiscard]] ENGINE_API float duration() const noexcept;
    /** @brief Whether the playhead is enabled. */
    [[nodiscard]] ENGINE_API bool playing() const noexcept;
    /** @brief Current playback rate. */
    [[nodiscard]] ENGINE_API float speed() const noexcept;
    /** @brief Whether the current and future clips repeat. */
    [[nodiscard]] ENGINE_API bool looping() const noexcept;

private:
    friend class Scene;
    Animator(Scene& scene, const std::vector<Entity>& nodes, std::shared_ptr<const ModelRig> rig);
    void update(float seconds);
    void evaluate();
    void refreshSkin();
    struct State;
    std::unique_ptr<State> state_;
};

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
    /** @brief Release components and detach direct children at their world poses. Return false for a stale or foreign ID. */
    ENGINE_API bool destroy(Entity id);
    /** @brief Destroy this entity and its current descendants. Return false for a stale ID. */
    ENGINE_API bool destroyTree(Entity id);
    /** @brief Test whether this scene owns a live ID. */
    [[nodiscard]] ENGINE_API bool alive(Entity id) const noexcept;
    /** @brief Snapshot matching IDs in creation order. Check alive() after destructive edits. */
    [[nodiscard]] ENGINE_API std::vector<Entity> query(Component required = Component::Transform) const;

    /** @brief Current world pose, borrowed until destruction of the entity. */
    [[nodiscard]] ENGINE_API const Transform& transform(Entity id) const;
    /** @brief Apply a pose to all components. Rebuild a collider while retaining motion. */
    ENGINE_API void setTransform(Entity id, const Transform& pose);

    /** @brief Instantiate a glTF, GLB or OBJ under a new placement root.
     *  Requires a current window. Failed imports leave no entities. */
    [[nodiscard]] ENGINE_API Entity loadModel(const std::string& filename);
    /** @brief True for imported roots with skinning or animation channels. */
    [[nodiscard]] ENGINE_API bool hasAnimator(Entity id) const;
    /** @brief Borrow the controller until the root is destroyed. Throws if absent. */
    [[nodiscard]] ENGINE_API Animator& animator(Entity id);
    /** @brief Advance animation only. Use instead of step for scenes without physics.
     *  Pass zero to refresh palettes after manually editing joints. */
    ENGINE_API void updateAnimations(float seconds);
    /** @brief Borrow a node label until rename or destruction. */
    [[nodiscard]] ENGINE_API const std::string& name(Entity id) const;
    /** @brief Set a non-unique, case-sensitive label. */
    ENGINE_API void setName(Entity id, const std::string& name);
    /** @brief First matching descendant in breadth-first order or Entity{} if absent. */
    [[nodiscard]] ENGINE_API Entity findChild(Entity id, const std::string& name,
                                               bool recursive = true) const;
    /** @brief Parent ID or Entity{} for a root. */
    [[nodiscard]] ENGINE_API Entity parent(Entity id) const;
    /** @brief Snapshot direct children in attachment order. */
    [[nodiscard]] ENGINE_API std::vector<Entity> children(Entity id) const;
    /** @brief Attach or detach (Entity{}). Preserve world pose by default. Dynamic bodies
     *  always keep their world poses. Reject cycles, singular parents and paths containing
     *  two positive-mass bodies before changing the tree. */
    ENGINE_API void setParent(Entity id, Entity parent = {}, bool keepWorld = true);
    /** @brief Borrow the parent-relative pose until destruction. Roots use world space. */
    [[nodiscard]] ENGINE_API const Transform& localTransform(Entity id) const;
    /** @brief Set a relative pose. Explicit edits to dynamic bodies teleport them. */
    ENGINE_API void setLocalTransform(Entity id, const Transform& pose);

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
    /** @brief Advance physics then animation once in seconds before drawing. */
    ENGINE_API void step(float seconds);

private:
    friend class Animator;
    void applyAnimation(Entity root, const std::vector<Entity>& nodes,
                        const std::vector<std::size_t>& targets, const std::vector<Transform>& poses);
    struct State;
    std::unique_ptr<State> state_;
};
