#pragma once

#include "engine_export.hpp"
#include "graphicsBackend.hpp"

#include <glm/glm.hpp>
#include <vector>

/** @brief Vertex winding that marks a front-facing triangle. */
enum class FrontFaceWinding { CounterClockwise, Clockwise };

/** @brief Depth comparison for the engine's standard near-to-far depth buffer. */
enum class DepthComparison { Less, LessEqual };

/** @brief Select basic triangle rasterization. */
enum class RasterMode { Fill, Wireframe };

/** @brief Scene-linear lighting with final Reinhard tone mapping. Exposure multiplies radiance. */
struct HDRSettings {
    bool enabled = false;
    float exposure = 1.0f;
};

/** @brief Glow from scene luminance above threshold. Radius scales the Gaussian sample spacing. */
struct BloomSettings {
    bool enabled = false;
    float threshold = 1.0f;
    float intensity = 0.15f;
    float radius = 1.0f;
};

/** @brief Graphics state shared by all windows in the current engine session. */
struct GraphicsSettings {
    /** @warning Enabling culling hides back sides of 2D meshes and triangles with reversed winding. Negative scale can reverse winding. */
    bool backfaceCulling = false;
    /** @warning Changing winding also changes which faces the built-in lighting treats as back-facing. */
    FrontFaceWinding frontFace = FrontFaceWinding::CounterClockwise;
    /** @warning Disabling depth testing makes draws order-dependent and also prevents depth writes. */
    bool depthTest = true;
    /** @warning Disabling depth writes can produce incorrect occlusion. Frame clearing still clears depth. */
    bool depthWrite = true;
    /** @warning LessEqual lets later fragments at equal depth overwrite earlier ones. */
    DepthComparison depthComparison = DepthComparison::Less;
    /** @warning Wireframe rasterizes triangle edges, including internal diagonals, instead of filled surfaces. */
    RasterMode rasterMode = RasterMode::Fill;
};

/** @brief Configure graphics on the main thread. Backend selection is available before window creation. */
class Core {
public:
    /** @brief Active API for this process. Set the asset root before the first graphics call. */
    static ENGINE_API GraphicsBackend backend();
    /** @brief Read inlay.renderer beside assets/. Defaults to OpenGL if missing. Invalid values throw. */
    static ENGINE_API GraphicsBackend preferredBackend();
    /** @brief Save the project API for the next launch. Main thread. Throws on write failure. */
    static ENGINE_API void setBackend(GraphicsBackend backend);

    /** @brief Synchronously read the selected scene before present, bottom-left origin, packed RGBA8.
     *  For diagnostics only. Readback waits for GPU work and clamps HDR values. */
    static ENGINE_API std::vector<unsigned char> readPixels(int x, int y, int width, int height);

    /** @brief Configure the next frame across windows. Exposure must be finite and positive. */
    static ENGINE_API void setHDR(const HDRSettings& settings);
    /** @brief Copy the requested HDR settings. */
    static ENGINE_API HDRSettings hdr();
    /** @brief Configure bloom. Threshold and intensity must be nonnegative, radius in (0, 4]. */
    static ENGINE_API void setBloom(const BloomSettings& settings);
    /** @brief Copy the requested bloom settings. */
    static ENGINE_API BloomSettings bloom();
    /** @brief Request 0 (off), 2, 4 or 8 samples for subsequent beginFrame calls across all windows.
     *  Throws for unsupported color/depth sample counts. Higher settings use more GPU memory. */
    static ENGINE_API void setMSAA(int samples);
    /** @brief Configured sample count. Zero by default. */
    static ENGINE_API int msaa();
    /** @brief Enable current-frame hierarchical depth culling from the next beginFrame.
     *  Off by default. Draw opaque occluders first for immediate draws. May incur GPU readbacks. */
    static ENGINE_API void setOcclusionCulling(bool enabled);
    /** @brief Requested Hi-Z setting, shared across windows. Depth is private to each window. */
    static ENGINE_API bool occlusionCulling();
    /** @brief Apply a positive finite display gamma to resolved RGB. 1 preserves existing output. */
    static ENGINE_API void setGamma(float gamma);
    /** @brief Current display adjustment, shared by all windows. */
    static ENGINE_API float gamma();
    /** @brief Get the configured graphics settings. Throws if there is no current context. */
    static ENGINE_API GraphicsSettings graphicsSettings();
    /** @brief Validate and apply settings for subsequent draws in every window. */
    static ENGINE_API void setGraphicsSettings(const GraphicsSettings& settings);
    /** @brief Cull back faces on all subsequent 2D and 3D draws. Front faces stay visible.
     *  @warning A mirrored transform or reversed index order can change which side is visible. */
    static ENGINE_API void setBackfaceCulling(bool enabled);
    /** @brief Restore the engine defaults, including disabled backface culling. */
    static ENGINE_API void resetGraphicsSettings();
};
