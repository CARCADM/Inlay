#pragma once

#include "engine_export.hpp"

#include <cstdint>
#include <memory>
#include <string>

enum class TextureWrap { Repeat, MirroredRepeat, ClampToEdge };
enum class TextureFilter { Nearest, Linear };
enum class MipmapFilter { Disabled, Nearest, Linear };

/** @brief Material sampling settings. Minification filtering applies within a mip level. */
struct TextureSampling {
    TextureWrap wrapU = TextureWrap::ClampToEdge;
    TextureWrap wrapV = TextureWrap::ClampToEdge;
    TextureWrap wrapW = TextureWrap::ClampToEdge;
    TextureFilter minFilter = TextureFilter::Linear;
    TextureFilter magFilter = TextureFilter::Linear;
    MipmapFilter mipmap = MipmapFilter::Linear;
};

/** @brief Cubemap filenames in face order. All six images must be equally sized squares. */
struct CubemapFaces {
    std::string positiveX, negativeX, positiveY, negativeY, positiveZ, negativeZ;
};

/** @brief Shared GPU image. Matching resolved paths reuse a live image, including ordered cubemap faces.
 *  Load and release on the main thread while a Window context is alive. Each slot samples independently. */
class Texture {
public:
    Texture() = default;
    /** @brief Load an image by filename relative to the asset root and generate mipmaps. */
    static ENGINE_API Texture load2D(const std::string& filename);
    /** @brief Load six oriented faces relative to the asset root and generate mipmaps. */
    static ENGINE_API Texture loadCubemap(const CubemapFaces& faces);
    /** @brief True while the reload signature exists, including when unloaded. */
    bool valid() const noexcept { return static_cast<bool>(state_); }
    ENGINE_API int width() const noexcept;
    ENGINE_API int height() const noexcept;
    /** @brief Includes the original full-resolution level. */
    ENGINE_API int mipLevels() const noexcept;
private:
    friend class GPUResourceManager;
    friend class Renderer;
    friend struct ModelImporter;
    static Texture embedded(const std::string& model, unsigned index,
                            const unsigned char* data, unsigned length);
    friend class SpriteSheet;
    friend class ScopedTextureBindings;
    friend struct TextureAccess;
    friend class DirectionalShadowMap;
    struct State;
    explicit Texture(std::shared_ptr<State> state);
    bool isCubemap() const noexcept;
    bool hasTransparency(bool refresh = true) const;
    std::uint64_t revision() const noexcept;
    void bind(unsigned int unit, const TextureSampling& sampling) const;
    std::shared_ptr<State> state_;
};

class Renderer;

/** @brief Main-thread resource controls shared by all windows. File-backed textures and
 *  indexed meshes have independent budgets. Unloading keeps the data needed for the next draw. */
class GPUResourceManager {
public:
    /** @brief Set the vertex and index byte limit. Zero is unlimited. Rejects limits below usage. */
    static ENGINE_API void setGeometryBudget(std::uint64_t bytes);
    /** @brief Configured geometry limit in bytes. */
    static ENGINE_API std::uint64_t geometryBudget() noexcept;
    /** @brief Resident vertex and index payload bytes across windows. */
    static ENGINE_API std::uint64_t geometryUsage() noexcept;
    /** @brief Count each resident mesh once. */
    static ENGINE_API std::uint64_t geometryCount() noexcept;
    /** @brief Mesh upload size in bytes, including while unloaded. */
    static ENGINE_API std::uint64_t sizeBytes(const Renderer& mesh) noexcept;
    /** @brief Check for live vertex and index buffers without uploading. */
    static ENGINE_API bool isResident(const Renderer& mesh) noexcept;
    /** @brief Restore buffers from retained CPU data. Throws for moved meshes or unavailable capacity. */
    static ENGINE_API void load(const Renderer& mesh);
    /** @brief Release GPU geometry until next use, preserving draw registration and material. */
    static ENGINE_API bool unload(const Renderer& mesh) noexcept;
    /** @brief Explicitly release least recently used meshes down to a byte target. Returns freed bytes. */
    static ENGINE_API std::uint64_t trimGeometryTo(std::uint64_t bytes);

    /** @brief Limit resident texture bytes. Zero means unlimited. Rejects limits below current usage. */
    static ENGINE_API void setBudget(std::uint64_t bytes);
    /** @brief Configured byte limit. */
    static ENGINE_API std::uint64_t budget() noexcept;
    /** @brief Estimated bytes of unique resident texture images. */
    static ENGINE_API std::uint64_t usage() noexcept;
    /** @brief Count of unique resident images, with a cubemap counted once. */
    static ENGINE_API std::uint64_t residentCount() noexcept;
    /** @brief Last successful size including mipmaps, even while unloaded. Empty handles return zero. */
    static ENGINE_API std::uint64_t sizeBytes(const Texture& texture) noexcept;
    /** @brief Check GPU residency without loading the image. */
    static ENGINE_API bool isResident(const Texture& texture) noexcept;
    /** @brief Upload now. Throws on empty handle, unavailable source, device or budget failure. */
    static ENGINE_API void load(const Texture& texture);
    /** @brief Free shared storage and samplers until next use. Returns true if storage was released. */
    static ENGINE_API bool unload(const Texture& texture) noexcept;
    /** @brief Explicitly evict least recently used images down to target bytes. Returns bytes released. */
    static ENGINE_API std::uint64_t trimTo(std::uint64_t bytes);
};

/** @brief Independent image and sampling settings for a material slot. */
struct TextureBinding {
    Texture image;
    TextureSampling sampling;
};
