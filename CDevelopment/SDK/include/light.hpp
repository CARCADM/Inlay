#pragma once

#include "engine_export.hpp"

#include "transform.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

/** @brief Select how a light reaches surfaces. */
enum class LightType { Directional = 0, Point = 1, Spot = 2 };

/** @brief Editable light in world space. Rotation aims directional and spot lights along local -Z. */
struct Light {
    LightType type = LightType::Directional;
    /** @brief Position for point and spot lights, rotation for directional and spot lights. Scale is ignored. */
    Transform transform;
    /** @brief Finite, nonnegative RGB light color. */
    glm::vec3 color{1.0f};
    /** @brief Finite, nonnegative brightness multiplier. */
    float intensity = 1.0f;
    /** @brief Positive distance in scene units where a point or spot light fades to zero. */
    float range = 10.0f;
    /** @brief Spot half angles in degrees. Use 0 <= inner < outer <= 90. */
    float innerAngleDegrees = 20.0f;
    float outerAngleDegrees = 30.0f;
    /** @brief Allow opaque casters to block this light. Both light flags must be enabled for shadows. */
    bool castShadows = true;
    /** @brief Allow receivers to attenuate this light's direct contribution. Ambient lighting is unaffected. */
    bool receiveShadows = true;
    /** @brief Fraction of direct light removed in full shadow, in [0,1]. */
    float shadowStrength = 1.0f;
    /** @brief Depth comparison offset in normalized shadow depth units, in [0,1]. */
    float shadowBias = 0.00005f;
    /** @brief Filter radius in texels. 0 uses one depth comparison, 1 uses 3x3 and 2 uses 5x5. */
    int shadowFilterRadius = 1;
    /** @brief Larger values claim shadow faces first. Equal priorities keep registration order. */
    int shadowPriority = 0;
};

/** @brief World-space box covering shadow casters and receivers. Use finite bounds with positive extents. */
struct DirectionalShadowBounds {
    Vector minimum{-10.0f, -5.0f, -10.0f};
    Vector maximum{10.0f, 10.0f, 10.0f};
};

/** @brief Own the lights for one scene. Share the collection across draws.
 *  After the first draw, release the scene on the main thread before the last Window. */
class SceneLighting {
public:
    using LightId = std::uint64_t;
    /** @brief Compatibility width of legacy uniform arrays. SSBO lights use the hardware block limit. */
    static constexpr std::size_t legacyLightCount = 16;
    [[deprecated("Use size() for the live scene count")]]
    static constexpr std::size_t maxLights = legacyLightCount;

    ENGINE_API SceneLighting();
    /** @brief Release the scene storage buffer and shadow maps and detach from automatic draws. */
    ENGINE_API ~SceneLighting();
    SceneLighting(const SceneLighting&) = default;
    SceneLighting& operator=(const SceneLighting&) = default;
    SceneLighting(SceneLighting&&) noexcept = default;
    SceneLighting& operator=(SceneLighting&&) noexcept = default;

    /** @brief Select this scene for automatically drawn 3D objects until replaced or destroyed. */
    ENGINE_API void activate() const noexcept;

    /** @brief Finite, nonnegative ambient RGB shared by the scene. */
    glm::vec3 ambientColor{0.2f};
    /** @brief World-space coverage shared by directional lights. */
    DirectionalShadowBounds shadowBounds;
    /** @brief Positive square map size in pixels per light face, within GPU limits. */
    int shadowResolution = 1024;
    /** @brief Limit shadow faces in descending priority order. Zero disables shadows. */
    int shadowLayerBudget = 96;

    /** @brief Add a copy of the light. Returns a scene-local ID. The renderer checks the GPU storage limit on upload. */
    ENGINE_API LightId addLight(const Light& light);
    /** @brief Remove by ID. Returns false if the ID does not exist in this scene. */
    ENGINE_API bool removeLight(LightId id);
    /** @brief Edit an owned light. Throws std::out_of_range for a missing ID.
     *  Adding or removing lights can invalidate references. Use the ID to look the light up again. */
    ENGINE_API Light& light(LightId id);
    ENGINE_API const Light& light(LightId id) const;
    [[nodiscard]] std::size_t size() const noexcept { return lights_.size(); }

private:
    friend class Renderer;
    friend class DirectionalShadowMap;
    struct Entry {
        LightId id;
        Light light;
    };

    std::size_t indexOf(LightId id) const;
    std::vector<Entry> lights_;
    LightId nextId_ = 1;
};
