#pragma once

#include "engine_export.hpp"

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
    bool valid() const noexcept { return static_cast<bool>(state_); }
    ENGINE_API int width() const noexcept;
    ENGINE_API int height() const noexcept;
    /** @brief Includes the original full-resolution level. */
    ENGINE_API int mipLevels() const noexcept;
private:
    friend class Renderer;
    friend class ScopedTextureBindings;
    friend class DirectionalShadowMap;
    struct State;
    explicit Texture(std::shared_ptr<State> state);
    bool isCubemap() const noexcept;
    bool hasTransparency() const noexcept;
    void bind(unsigned int unit, const TextureSampling& sampling) const;
    std::shared_ptr<State> state_;
};

/** @brief Independent image and sampling settings for a material slot. */
struct TextureBinding {
    Texture image;
    TextureSampling sampling;
};
