#pragma once

#include "engine_export.hpp"

#include <glm/glm.hpp>

/** @brief Vertex winding that marks a front-facing triangle. */
enum class FrontFaceWinding { CounterClockwise, Clockwise };

/** @brief Depth comparison for the engine's standard near-to-far depth buffer. */
enum class DepthComparison { Less, LessEqual };

/** @brief Select basic triangle rasterization. */
enum class RasterMode { Fill, Wireframe };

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

/** @brief Configure the shared render context on the main thread after creating a Window. */
class Core {
public:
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
