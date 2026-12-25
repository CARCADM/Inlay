#pragma once

#include "PhysicsObject.hpp"
#include "engine_export.hpp"

#include <cstdint>
#include <functional>
#include <memory>

/** @brief Own a simulation of up to 1024 rigid bodies. Access one world from one thread.
 *  Gravity is -9.81 on Y. Positions and velocities use scene units and seconds. */
class PhysicsWorld {
public:
    using BodyId = std::uint64_t;

    ENGINE_API PhysicsWorld();
    ENGINE_API ~PhysicsWorld();
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    /** @brief Copy a positive-volume body and return a world-local ID. Zero mass is static.
     *  Set gravityFactor to zero for a flying body. Invalid shapes or motion throw.
     *  Speed limits also apply to setters and resets. Linear speed is capped at
     *  500 units per second and angular speed at 15 pi radians per second. */
    ENGINE_API BodyId addBody(const PhysicsObject& object, float gravityFactor = 1.0f);
    /** @brief Replace all body settings and pose, preserving the ID and any linked transform.
     *  Use for collider or mass changes. A linked body must respect the scene hierarchy.
     *  The previous body survives invalid input. */
    ENGINE_API void replaceBody(BodyId id, const PhysicsObject& object, float gravityFactor = 1.0f);
    /** @brief Rebuild a collider at a new pose and scale, preserving motion and gravity. */
    ENGINE_API void setTransform(BodyId id, const Transform& transform);
    /** @brief Clear this world's physics buffer and detach linked objects. */
    ENGINE_API void clear() noexcept;
    /** @brief Release a body. Returns false for an unknown ID. */
    ENGINE_API bool removeBody(BodyId id);
    /** @brief Return a snapshot. All operations except removeBody throw for unknown IDs. */
    [[nodiscard]] ENGINE_API PhysicsObject body(BodyId id) const;
    /** @brief Replace a dynamic body's world-space velocity and wake it if moving. */
    ENGINE_API void setVelocity(BodyId id, Vector velocity);
    /** @brief Set world angular velocity in radians per second. Locked components are discarded. */
    ENGINE_API void setAngularVelocity(BodyId id, Vector angularVelocity);
    /** @brief Set finite nonnegative friction for a static or dynamic body. */
    ENGINE_API void setFriction(BodyId id, float friction);
    /** @brief Restore the original orientation, clear spin and teleport with the specified linear velocity. */
    ENGINE_API void resetBody(BodyId id, Vector position, Vector velocity = {});
    /** @brief Advance by 0 to 1 second in substeps of at most 1/120 second. Throws on solver capacity errors. */
    ENGINE_API void step(float seconds);
    /** @brief Whether the solver recorded this pair in the last simulation substep. */
    [[nodiscard]] ENGINE_API bool hadContact(BodyId first, BodyId second) const;

private:
    friend class Scene;
    // Scene owns stable links and callback targets until the world detaches them.
    struct Link {
        PhysicsWorld* world = nullptr;
        BodyId id = 0;
        bool dynamic = false;
        std::function<void(const PhysicsObject&)> validate;
        std::function<void(const Transform&)> publish;
    };
    void linkBody(BodyId id, Link& link);
    // Commit during the same scene edit, while the linked body is still alive.
    std::function<void()> prepareStaticMove(BodyId id, const Transform& pose);
    BodyId createBody(const PhysicsObject& object, float gravityFactor);
    struct State;
    std::unique_ptr<State> state_;
};
