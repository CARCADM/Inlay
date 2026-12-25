#pragma once

#include "engine_export.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

/** @brief Copyable managed shader; no native handle is exposed. Last owner must die before the last Window. */
class Shader {
public:
    /** @brief Empty shader selects a renderer's built-in fallback. */
    Shader() = default;
    /** @brief Compile a graphics or compute asset. Use ShaderCompiler for caching across loads.
     *  Paired SiSL stages work on both APIs. DX11 prefers a .dx11.inlay HLSL companion
     *  when an .inlay path is requested. OpenGL reads the original GLSL file. */
    static ENGINE_API Shader load(const std::string& filename);
    /// Enable or bypass disk cache reads and writes for future links. Main thread, on by default.
    static ENGINE_API void setCacheEnabled(bool enabled);
    /// Reports the process-wide disk cache setting. Live program sharing is independent.
    [[nodiscard]] static ENGINE_API bool cacheEnabled();
    /// True if the most recent load or reload restored a program binary or compiled stages from disk.
    [[nodiscard]] ENGINE_API bool loadedFromCache() const noexcept;
    /** @brief Recompile this asset from the current root on the main thread. Updates all shared copies.
     *  Throws on failure or a change between graphics and compute, preserving the working program. */
    ENGINE_API void reload();
    /** @brief True for a compute-only program. */
    [[nodiscard]] ENGINE_API bool isCompute() const noexcept;
    /** @brief True when a graphics program includes a triangle-input geometry stage. */
    [[nodiscard]] ENGINE_API bool hasGeometry() const noexcept;
    /** @brief Dispatch workgroups with a read/write float array at OpenGL binding 1 or DX11 u1.
     *  Returns the synchronized result. Requires a current window on the main thread. */
    [[nodiscard]] ENGINE_API std::vector<float> dispatch(const std::vector<float>& data, unsigned groupsX = 1,
                                                        unsigned groupsY = 1, unsigned groupsZ = 1) const;
    /** @brief Whether this object references a compiled program. */
    bool valid() const noexcept { return static_cast<bool>(state_); }
private:
    struct State;
    std::shared_ptr<State> state_;
    explicit Shader(std::shared_ptr<State> state) : state_(std::move(state)) {}
    friend class ShaderCompiler;
    friend class Renderer;
    friend class DirectionalShadowMap;
};

/** @brief Load a native shader or paired .vert.sisl and .frag.sisl shaders by stem.sisl under assets. */
class ShaderCompiler {
public:
    /** @brief Register/cache an asset-relative path. Errors include filename, stage, and driver log where applicable. */
    ENGINE_API Shader registerShader(const std::string& filename);
    /** @brief Reload the cached shader and its material references, or register it on first use. */
    ENGINE_API Shader reloadShader(const std::string& filename);
    /** @brief Shared built-in SiSL shader for unlit 2D materials. */
    static ENGINE_API Shader builtin2D();
    /** @brief Shared SiSL metallic-roughness PBR shader for directional, point and spot lighting. */
    static ENGINE_API Shader builtin3D();
private:
    friend class DirectionalShadowMap;
    friend class Renderer;
    static Shader shadowDepth();
    static Shader compile(const std::string& vertex, const std::string& fragment, const std::string& label,
                          const std::string& geometry = {}, const std::string& compute = {},
                          bool sislSource = false);
    std::unordered_map<std::string, Shader> shaders_;
};
