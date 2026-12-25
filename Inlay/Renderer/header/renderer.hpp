#pragma once

#include "engine_export.hpp"

#include "light.hpp"
#include "shader.hpp"
#include "transform.hpp"
#include "texture.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>
#include <memory>
#include <string>
#include <utility>

namespace graphics { struct Influence; }

// CPU-side viewpoint. The first Viewer becomes active automatically.
// Only one can be active globally, across all windows. Main-thread use only.
/** @brief World-space viewpoint with persistent transform and projection. At most one Viewer is active across all windows; use on the main thread. */
class Viewer {
public:
    /** @brief Create a viewpoint; automatically activate it only when no Viewer is active. */
    ENGINE_API Viewer();
    /** @brief Clear active selection if this Viewer is selected; no fallback is chosen. */
    ENGINE_API ~Viewer();
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Viewer(const Viewer&) = delete;
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Viewer& operator=(const Viewer&) = delete;
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Viewer(Viewer&&) = delete;
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Viewer& operator=(Viewer&&) = delete;

    /** @brief Persistent world transform; edits affect subsequent draws or camera matrix queries. */
    Transform transform;
    /** @brief Projection matrix, identity by default. Set orthographic/perspective projection and target aspect yourself. */
    glm::mat4 projection{1.0f};

    /** @brief Select this Viewer globally, replacing the previous active viewpoint. */
    ENGINE_API void activate() noexcept;
    /** @brief Select the supplied Viewer globally; equivalent to viewer.activate(). */
    static void activate(Viewer& viewer) noexcept { viewer.activate(); }
    /** @brief Clear selection only if this Viewer is currently active. */
    ENGINE_API void deactivate() noexcept;
    /** @brief Return the selected Viewer, or nullptr when none is active. Pointer is non-owning. */
    static ENGINE_API Viewer* active() noexcept;
    /** @brief Return the inverse world transform. Throws invalid_argument for nonfinite or noninvertible transforms. */
    ENGINE_API glm::mat4 viewMatrix() const;
    /** @brief Return projection * viewMatrix(); transform validation is the same as viewMatrix(). */
    ENGINE_API glm::mat4 viewProjectionMatrix() const;
};

/** @brief Persistent unlit background shared by all windows. Use a perspective Viewer. */
struct Skybox {
    /** @brief Six faces from Texture::loadCubemap, shared until cleared or the final window closes. */
    Texture cubemap;
    /** @brief Nonnegative RGB multiplier and brightness, both default to neutral. */
    glm::vec3 tint{1.0f};
    float intensity = 1.0f;
    /** @brief Right-handed rotation about world Y, in degrees. */
    float yaw = 0.0f;
    bool enabled = true;
};

/** @brief Choose the default material/shader for a custom mesh. */
enum class RenderType { TwoD, ThreeD };

/** @brief Equal-size grid with symmetric outer margins and gaps between cells, in pixels. */
struct SpriteGrid {
    int columns = 1, rows = 1;
    int paddingX = 0, paddingY = 0;
    int spacingX = 0, spacingY = 0;
};

struct UVRegion;

/** @brief Per-material animation on the event clock. Default construction selects the whole texture. */
class SpriteSheet {
public:
    SpriteSheet() = default;
    /** @brief Validate a grid against a 2D image. Throws for partial or empty cells or invalid FPS. */
    ENGINE_API SpriteSheet(const Texture& image, SpriteGrid grid, float fps = 0);
    /** @brief Zero means no sheet. */
    int frameCount() const noexcept { return count_; }
    /** @brief Get the zero-based frame in top-left row-major order. Requires a configured sheet. */
    ENGINE_API int frame() const;
    /** @brief Select a valid zero-based index and restart its interval. Throws on invalid indices. */
    ENGINE_API void setFrame(int index);
    /** @brief Advance one frame, wrapping at the end. */
    ENGINE_API void step();
    /** @brief Move back one frame, wrapping at the start. */
    ENGINE_API void backstep();
    /** @brief Read the playback rate in frames per second. */
    float frameRate() const noexcept { return fps_; }
    /** @brief Set a finite nonnegative FPS. Zero pauses on the current frame. */
    ENGINE_API void setFrameRate(float fps);
    /** @brief Apply a renderable's local UV transform inside the selected cell. */
    ENGINE_API UVRegion region(const Texture& image, const UVRegion& local) const;

private:
    SpriteGrid grid_;
    int count_ = 0;
    int index_ = 0;
    float fps_ = 0;
    double start_ = 0;
};

/** @brief Copyable per-object surface properties; assign or edit at runtime. Empty shader uses the mesh's dimensional default. */
struct Material {
    /** @brief Managed surface shader; empty selects the mesh's dimensional default. */
    Shader shader;
    /** @brief RGB surface tint, finite and nonnegative. */
    glm::vec3 baseColor{1.0f};
    /** @brief RGB ambient reflectance used by the built-in 3D shader. */
    glm::vec3 ambientColor{0.2f};
    /** @brief RGB diffuse reflectance used by the built-in 3D shader. */
    glm::vec3 diffuseColor{1.0f};
    /** @brief Legacy specular reflectance for custom shaders. */
    glm::vec3 specularColor{0.35f};
    /** @brief Legacy specular exponent >= 1 for custom shaders. */
    float shininess = 32.0f;
    /** @brief Alpha in [0,1]; values below one blend when alphaCutoff is zero. */
    float opacity = 1.0f;
    /** @brief Optional 2D surface image, sampled using the renderable's UVs. */
    TextureBinding texture2D;
    /** @brief Optional cubemap, sampled by local direction in the built-in shaders. */
    TextureBinding cubemap;
    /** @brief Allow this opaque or cutout 3D mesh to contribute depth to scene shadows. */
    bool castShadows = true;
    /** @brief Apply scene shadows when drawing this 3D mesh with a compatible shader. */
    bool receiveShadows = true;
    /** @brief Metallic fraction, perceptual roughness and ambient occlusion in [0,1]. */
    float metallic = 0.0f;
    float roughness = 0.5f;
    float ambientOcclusion = 1.0f;
    /** @brief Linear RGB emission and nonnegative radiance multiplier. */
    glm::vec3 emissiveColor{0.0f};
    float emissiveStrength = 1.0f;
    /** @brief Nonnegative tangent-space normal map XY multiplier. */
    float normalScale = 1.0f;
    /** @brief Linear tangent-space normals (+Y) and red-channel scalar maps. */
    TextureBinding normalMap, metallicMap, roughnessMap, occlusionMap;
    /** @brief sRGB image multiplied by emissiveColor and emissiveStrength. */
    TextureBinding emissiveMap;
    /** @brief Read metallic from blue and roughness from green for packed glTF maps. */
    bool packedMetalRough = false;
    /** @brief Ignore surface texture alpha for opaque imported materials. */
    bool ignoreTextureAlpha = false;
    /** @brief Zero enables normal blending. Values in (0,1] discard lower alpha in built-in color and
     *  shadow passes and render surviving fragments as opaque. Custom shaders implement their own discard. */
    float alphaCutoff = 0.0f;
    /** @brief Playback state for texture2D. Assign {} to use the entire image again. */
    SpriteSheet spriteSheet;
    /** @brief Install a 2D grid at frame zero with nearest sampling and no mip filtering. */
    ENGINE_API void setSpriteSheet(const Texture& image, SpriteGrid grid, float fps = 0);
};

/** @brief Renderable UV transform. Select a sprite region with offset and scale in normalized coordinates. */
struct UVRegion {
    Vector2 offset;
    Vector2 scale{1.0f};
};

/** @brief Directional light for one object's draw; direction is the direction light travels in world space. */
struct Lighting {
    /** @brief Finite nonzero world-space direction in which light travels. */
    glm::vec3 direction{-0.5f, -1.0f, -0.8f};
    /** @brief Nonnegative RGB diffuse/specular light intensity. */
    glm::vec3 color{1.0f};
    /** @brief Nonnegative RGB ambient illumination. */
    glm::vec3 ambientColor{1.0f};
};

class Renderer;

/** @brief Cached depth layers for a scene, also exposed as SceneShadows. Construct without a context, but prepare and destroy
 *  GPU resources with a current Window context. Main-thread only. */
class DirectionalShadowMap {
public:
    ENGINE_API DirectionalShadowMap();
    ENGINE_API ~DirectionalShadowMap();
    DirectionalShadowMap(const DirectionalShadowMap&) = delete;
    DirectionalShadowMap& operator=(const DirectionalShadowMap&) = delete;

    /** @brief Prepare all enabled lights using scene settings. Borrows the supplied meshes during this call.
     *  Call after changes and before immediate draws with the same live scene. DrawBuffer does this automatically. */
    ENGINE_API void prepare(const SceneLighting& scene, const std::vector<const Renderer*>& casters);

    /** @brief Prepare only the specified directional light, reusing depth when inputs are unchanged.
     *  Borrows casters only during the call. Draw with the same live scene collection.
     *  Call before drawing receivers, after edits to the lights, bounds or casters.
     *  Requested resolution must be positive and within the GPU texture limit. */
    ENGINE_API void prepare(const SceneLighting& scene, SceneLighting::LightId light,
                           const DirectionalShadowBounds& bounds,
                           const std::vector<const Renderer*>& casters, int resolution = 1024);

private:
    friend class Renderer;
    struct State;
    std::unique_ptr<State> state_;
    void prepareLights(const SceneLighting& scene, const std::vector<const Renderer*>& casters,
                       const DirectionalShadowBounds& bounds, int resolution, SceneLighting::LightId selected);
};

/** @brief Shared shadow preparation for directional, point and spot lights. */
using SceneShadows = DirectionalShadowMap;

/** @brief Own an indexed triangle mesh and its material. CPU geometry is retained for automatic
 *  reupload after unloading. A draw can throw if the geometry budget cannot accommodate it. Requires a current Window; destroy before the last Window. */
class Renderer {
public:
    /** @brief Upload indexed triangles. Optional normals and UVs must match the point count. Omitted attributes are generated. */
    ENGINE_API Renderer(const std::vector<glm::vec3>& points,
             const std::vector<unsigned int>& indices,
             const std::vector<glm::vec3>& normals = {},
             RenderType type = RenderType::ThreeD,
             const std::vector<Vector2>& texCoords = {});
    /** @brief Copy indexed triangles from caller-owned arrays. Optional normals and UVs each contain pointCount entries. */
    ENGINE_API Renderer(const glm::vec3* points, std::size_t pointCount,
             const unsigned int* indices, std::size_t indexCount,
             const glm::vec3* normals = nullptr,
             RenderType type = RenderType::ThreeD,
             const Vector2* texCoords = nullptr);
    /** @brief Unregister and release owned GPU resources; the context must remain current. */
    ENGINE_API ~Renderer();
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Renderer(const Renderer&) = delete;
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Renderer& operator=(const Renderer&) = delete;
    /** @brief Transfer GPU ownership from other; unregister the source. */
    ENGINE_API Renderer(Renderer&& other) noexcept;
    /** @brief Unregister both meshes and transfer GPU ownership; requires a current context. */
    ENGINE_API Renderer& operator=(Renderer&& other) noexcept;

    /** @brief Load an asset-relative static OBJ on the main thread with a current Window.
     *  Merge all triangle groups into one lit mesh with one material. Ignores MTL files.
     *  Throws for unsupported formats, unreadable assets or unusable geometry. */
    static ENGINE_API Renderer loadModel(const std::string& filename);

    /** @brief Create an XY rectangle with full-image UVs. Its front faces +Z with default winding. */
    static ENGINE_API Renderer rectangle(float width = 1.0f, float height = 1.0f);
    /** @brief Create a centered equilateral XY triangle with UVs. Its front faces +Z with default winding. */
    static ENGINE_API Renderer triangle(float side = 1.0f);
    /** @brief Create a unique origin-centered cube with flat face normals. Side length must be finite and positive. */
    static ENGINE_API Renderer cube(float side = 1.0f);
    // Regular prism along Z, centered at the origin; radius is circumradius.
    /** @brief Create a unique regular prism along Z. Radius is circumradius; depth is positive; sides must be 3..4096 (default: triangular). */
    static ENGINE_API Renderer prism(float radius = 0.5f, float depth = 1.0f,
                          unsigned int sides = 3);

    /** @brief Borrow a live mesh until removal, move or destruction. Draw it at each drawable Window::present().
     *  Buffered 3D meshes draw opaque first, then blended back to front. 2D slots keep their order.
     *  Returns false for a duplicate. Uses the active Viewer and the scene set by setDrawBufferScene().
     *  Registration is main-thread only and does not transfer ownership. A moved-from mesh throws logic_error. */
    static ENGINE_API bool RegisterRenderable(const Renderer& renderable);
    /** @brief Unregister a mesh without destroying it. Returns true if it was registered. Main-thread only. */
    static ENGINE_API bool RemoveRenderable(const Renderer& renderable) noexcept;
    /** @brief Clear the global draw buffer without destroying any meshes. Main-thread only. */
    static ENGINE_API void PurgeDrawBuffer() noexcept;
    /** @brief Use this scene for buffered 3D draws. Borrows it until replaced or destroyed.
     *  Uses all enabled scene lights for automatic shadows. Pass nullptr for fallback lighting. Main-thread only. */
    static ENGINE_API void setDrawBufferScene(const SceneLighting* scene) noexcept;

    /** @brief Persistent world transform; edits affect subsequent draws or camera matrix queries. */
    Transform transform;
    /** @brief Remap this mesh's UVs as offset + uv * scale at draw time. */
    UVRegion uvRegion;
    /** @brief Persistent surface and managed shader; copy/replace to switch materials. */
    Material material;

    /** @brief Replace the global sky on the main thread before the first draw. Requires a live window. */
    static ENGINE_API void setSkybox(const Skybox& sky);
    /** @brief Copy current settings. Release the shared texture before destroying the last window. */
    static ENGINE_API Skybox skybox();
    /** @brief Release the global sky and return to the window clear color. */
    static ENGINE_API void clearSkybox() noexcept;
    /** @brief Per-object directional fallback for draws without a SceneLighting argument. */
    Lighting lighting;
    /** @brief Restore the default material and shader, clearing all image slots. Mesh UVs are preserved. */
    ENGINE_API void resetMaterial();
    /** @brief Return the dimensional default chosen when this mesh was created. */
    RenderType renderType() const noexcept { return type_; }

    /** @brief Allow camera frustum and optional Hi-Z tests (default). Disable for shaders that
     *  extend mesh bounds or override fragment depth. Shadows test their own light views. */
    ENGINE_API void setFrustumCulling(bool enabled);

    // One immediate indexed-triangle draw, for this frame only.
    // No-argument drawing uses the active Viewer, or identity if none is active.
    // An explicit matrix bypasses the active Viewer for this draw only.
    /** @brief Draw once using the active Viewer, or identity when none is active. Call every frame; throws for invalid shaders or a moved-from mesh. */
    ENGINE_API void draw() const;
    /** @brief Draw with an explicit projection * view and world camera position, bypassing the active Viewer. */
    ENGINE_API void draw(const glm::mat4& viewProjection, const glm::vec3& cameraPosition = {0, 0, 5}) const;
    /** @brief Draw with scene lights and the active Viewer, or identity when no Viewer is active.
     *  Throws std::invalid_argument for invalid light parameters used by the shader. */
    ENGINE_API void draw(const SceneLighting& scene) const;
    /** @brief Draw with scene lights and an explicit camera. */
    ENGINE_API void draw(const SceneLighting& scene, const glm::mat4& viewProjection,
              const glm::vec3& cameraPosition = {0, 0, 5}) const;
    /** @brief Draw with scene lighting and prepared scene shadows using the active viewer. */
    ENGINE_API void draw(const SceneLighting& scene, const DirectionalShadowMap& shadows) const;
    /** @brief Draw with scene lighting, a prepared shadow map and an explicit camera. */
    ENGINE_API void draw(const SceneLighting& scene, const DirectionalShadowMap& shadows,
                        const glm::mat4& viewProjection, const glm::vec3& cameraPosition = {0, 0, 5}) const;
    /** @brief Alias of draw(); uses the active Viewer or identity for this frame. */
    void render() const { draw(); }
    /** @brief Alias of draw(viewProjection); explicit camera matrix bypasses Viewer selection. */
    void render(const glm::mat4& viewProjection, const glm::vec3& cameraPosition = {0, 0, 5}) const
    {
        draw(viewProjection, cameraPosition);
    }
    /** @brief Alias of draw(scene). */
    void render(const SceneLighting& scene) const { draw(scene); }
    /** @brief Alias of draw(scene, shadows). */
    void render(const SceneLighting& scene, const DirectionalShadowMap& shadows) const { draw(scene, shadows); }

private:
    friend class DirectionalShadowMap;
    static void drawRegistered();
    bool visibleIn(const glm::mat4& viewProjection) const;
    bool usesBlending(bool refresh = true) const;
    bool castsShadow() const;
    void drawWithLighting(const SceneLighting* scene, const glm::mat4& viewProjection,
                          const glm::vec3& cameraPosition, const DirectionalShadowMap* shadows = nullptr,
                          bool buffered = false) const;
    static void prepareSceneLights(const SceneLighting& scene, const DirectionalShadowMap* shadows);
    friend class GPUResourceManager;
    struct Geometry;
    friend struct ModelImporter;
    friend class Animator;
    using Influence = graphics::Influence;
    void attachWeights(std::vector<Influence> influences, unsigned jointCount);
    void setPalette(std::vector<glm::mat4> palette);
    std::vector<glm::mat4> palette_;
    glm::vec3 halfExtent_{0};
    Renderer() = default;
    std::shared_ptr<Geometry> geometry_;
    mutable std::size_t drawIndex_ = static_cast<std::size_t>(-1);
    bool frustumCulling_ = true;
    RenderType type_ = RenderType::ThreeD;
    glm::vec3 localCenter_{0};
    std::uint64_t geometryId_ = 0;
};
