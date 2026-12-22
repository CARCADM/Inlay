#include "texture.hpp"

#include "assets.hpp"
#include "windowpresentation.hpp"

#include <glad/gl.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <tuple>
#include <stdexcept>
#include <utility>
#include <vector>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace {
struct TexturePool {
    std::uint64_t budget = 0;
    std::uint64_t used = 0;
    std::uint64_t count = 0;
    std::uint64_t clock = 0;
};

TexturePool pool;

struct Image {
    int width = 0;
    int height = 0;
    bool transparent = false;
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{nullptr, stbi_image_free};
};

struct ImageLayout {
    int width = 0;
    int height = 0;
    int levels = 0;
    std::uint64_t bytes = 0;
};

// All cubemap faces must match. Price the whole allocation from the first
// header so a budget failure does not require decoding up to six RGBA images.
void checkLayout(ImageLayout& layout, int width, int height, std::size_t faces,
                 const std::string& filename)
{
    if (faces > 1 && (width != height || (layout.width && width != layout.width)))
        throw std::invalid_argument("Cubemap faces must be equally sized squares: '" + filename + "'");
    if (layout.width) return;
    layout.width = width;
    layout.height = height;
    for (;;) {
        layout.bytes += std::uint64_t(width) * height * 4 * faces;
        ++layout.levels;
        if (width == 1 && height == 1) break;
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
    }
    if (pool.budget && layout.bytes > pool.budget - pool.used) {
        throw std::runtime_error("Texture budget exceeded for '" + filename + "': need " +
            std::to_string(layout.bytes) + " bytes, available " + std::to_string(pool.budget - pool.used) +
            ". Unload textures or raise the budget before retrying.");
    }
}

Image readImage(const std::filesystem::path& path, GLint maximumSize,
                std::size_t faces, ImageLayout& layout)
{
    const auto filename = path.u8string();

    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Could not open texture '" + filename + "'");
    const auto length = file.tellg();
    if (length <= 0 || length > std::numeric_limits<int>::max())
        throw std::runtime_error("Invalid image file size for texture '" + filename + "'");
    std::vector<stbi_uc> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Could not read texture '" + filename + "'");

    Image image;
    int channels = 0;
    if (!stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                               &image.width, &image.height, &channels))
        throw std::runtime_error("Could not identify image for texture '" + filename + "'");
    if (image.width <= 0 || image.height <= 0 || image.width > maximumSize || image.height > maximumSize)
        throw std::runtime_error("Texture exceeds graphics device size limit: '" + filename + "'");
    checkLayout(layout, image.width, image.height, faces, filename);
    image.pixels.reset(stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                           &image.width, &image.height, &channels, STBI_rgb_alpha));
    if (!image.pixels) {
        const char* reason = stbi_failure_reason();
        throw std::runtime_error("Could not decode texture '" + filename + "': " +
                                 (reason ? reason : "unknown image error"));
    }
    if (image.width != layout.width || image.height != layout.height)
        throw std::runtime_error("Decoded size differs from texture header: '" + filename + "'");
    if (channels == 2 || channels == 4) {
        const auto totalBytes = static_cast<std::size_t>(image.width) * image.height * 4;
        for (std::size_t i = 3; i < totalBytes; i += 4) {
            if (image.pixels.get()[i] != 255) {
                image.transparent = true;
                break;
            }
        }
    }
    return image;
}

GLint wrapMode(TextureWrap wrap)
{
    switch (wrap) {
    case TextureWrap::Repeat: return GL_REPEAT;
    case TextureWrap::MirroredRepeat: return GL_MIRRORED_REPEAT;
    case TextureWrap::ClampToEdge: return GL_CLAMP_TO_EDGE;
    }
    return GL_CLAMP_TO_EDGE;
}

GLint minFilter(const TextureSampling& sampling)
{
    const bool linear = sampling.minFilter == TextureFilter::Linear;
    switch (sampling.mipmap) {
    case MipmapFilter::Nearest: return linear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
    case MipmapFilter::Linear: return linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
    case MipmapFilter::Disabled: break;
    }
    return linear ? GL_LINEAR : GL_NEAREST;
}
}

struct Texture::State {
    using Paths = std::vector<std::filesystem::path>;
    using SamplerKey = std::tuple<TextureWrap, TextureWrap, TextureWrap, TextureFilter, TextureFilter, MipmapFilter>;

    static auto& cache()
    {
        static std::map<Paths, std::weak_ptr<State>> images;
        return images;
    }

    std::uint64_t bytes = 0;
    std::uint64_t lastUse = 0;
    std::uint64_t revision = 0;
    Paths paths;
    std::map<SamplerKey, GLuint> samplers;
    GLuint id = 0;
    GLenum target;
    int width = 0, height = 0, levels = 0;
    bool transparent = false;

    explicit State(GLenum target) : target(target) {}
    ~State()
    {
        if (!paths.empty()) cache().erase(paths);
        release();
    }

    bool release() noexcept
    {
        if (!id) return false;
        for (const auto& sampler : samplers) glDeleteSamplers(1, &sampler.second);
        samplers.clear();
        glDeleteTextures(1, &id);
        id = 0;
        pool.used -= bytes;
        --pool.count;
        // Cached cutout shadows must recheck the alpha mask after an unload.
        ++revision;
        return true;
    }

    static void shutdown() noexcept
    {
        for (const auto& entry : cache()) {
            if (auto state = entry.second.lock()) state->release();
        }
        pool = {};
    }

    GLuint sampler(const TextureSampling& settings)
    {
        const SamplerKey key{settings.wrapU, settings.wrapV, settings.wrapW, settings.minFilter,
                             settings.magFilter, settings.mipmap};
        auto& handle = samplers[key];
        if (handle) return handle;
        glGenSamplers(1, &handle);
        if (!handle) throw std::runtime_error("Could not create a texture sampler");
        glSamplerParameteri(handle, GL_TEXTURE_WRAP_S, wrapMode(settings.wrapU));
        glSamplerParameteri(handle, GL_TEXTURE_WRAP_T, wrapMode(settings.wrapV));
        glSamplerParameteri(handle, GL_TEXTURE_WRAP_R, wrapMode(settings.wrapW));
        glSamplerParameteri(handle, GL_TEXTURE_MIN_FILTER, minFilter(settings));
        glSamplerParameteri(handle, GL_TEXTURE_MAG_FILTER,
                            settings.magFilter == TextureFilter::Linear ? GL_LINEAR : GL_NEAREST);
        return handle;
    }

    static Texture load(GLenum target, std::initializer_list<std::string> filenames)
    {
        // One resolved path identifies a 2D image. Six ordered paths identify a cubemap.
        Paths paths;
        for (const auto& name : filenames) paths.push_back(Assets::resolve(name));
        const auto found = cache().find(paths);
        if (found != cache().end()) {
            if (auto shared = found->second.lock()) {
                shared->ensureResident();
                return Texture(std::move(shared));
            }
        }
        auto state = std::make_shared<State>(target);
        state->paths = std::move(paths);
        state->ensureResident();
        cache()[state->paths] = state;
        return Texture(std::move(state));
    }

    void ensureResident()
    {
        if (!id) upload();
        lastUse = ++pool.clock;
    }

    void upload()
    {
        if (!glad_glGenTextures || !glGetString(GL_VERSION))
            throw std::runtime_error("Create a Window before loading textures");
        const bool cube = target == GL_TEXTURE_CUBE_MAP;
        GLint maximumSize = 0;
        glGetIntegerv(cube ? GL_MAX_CUBE_MAP_TEXTURE_SIZE : GL_MAX_TEXTURE_SIZE, &maximumSize);
        bool hasAlpha = false;
        ImageLayout layout;
        std::vector<Image> images;
        images.reserve(paths.size());
        for (const auto& path : paths) {
            images.push_back(readImage(path, maximumSize, paths.size(), layout));
            hasAlpha |= images.back().transparent;
        }
        const auto filename = paths.front().u8string();

        GLint previous = 0;
        glGetIntegerv(cube ? GL_TEXTURE_BINDING_CUBE_MAP : GL_TEXTURE_BINDING_2D, &previous);
        GLuint pending = 0;
        glGenTextures(1, &pending);
        if (!pending) throw std::runtime_error("Could not allocate texture '" + filename + "'");
        glBindTexture(target, pending);
        for (std::size_t i = 0; i < images.size(); ++i) {
            const auto& image = images[i];
            if (!cube) {
                // Mesh UVs start at the bottom-left. Cubemap faces use native face orientation.
                const auto stride = static_cast<std::size_t>(image.width) * 4;
                auto* pixels = image.pixels.get();
                for (int y = 0; y < image.height / 2; ++y)
                    std::swap_ranges(pixels + y * stride, pixels + (y + 1) * stride,
                                     pixels + (image.height - 1 - y) * stride);
            }
            const GLenum face = cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(i) : target;
            glTexImage2D(face, 0, GL_RGBA8, image.width, image.height, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.get());
        }
        glGenerateMipmap(target);
        GLint generatedWidth = 0;
        glGetTexLevelParameteriv(cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : target,
                                 layout.levels - 1, GL_TEXTURE_WIDTH, &generatedWidth);
        glBindTexture(target, static_cast<GLuint>(previous));
        if (generatedWidth != 1) {
            glDeleteTextures(1, &pending);
            throw std::runtime_error("Could not upload texture or generate mipmaps for '" + filename + "'");
        }

        // Publish only a complete image. A failed retry retains the prior signature and metadata.
        id = pending;
        width = images.front().width;
        height = images.front().height;
        levels = layout.levels;
        transparent = hasAlpha;
        bytes = layout.bytes;
        pool.used += bytes;
        ++pool.count;
        windowPresentation::setTextureCleanup(shutdown);
    }
};

Texture::Texture(std::shared_ptr<State> state) : state_(std::move(state)) {}
Texture Texture::load2D(const std::string& filename) { return State::load(GL_TEXTURE_2D, {filename}); }
Texture Texture::loadCubemap(const CubemapFaces& faces)
{
    return State::load(GL_TEXTURE_CUBE_MAP, {faces.positiveX, faces.negativeX,
        faces.positiveY, faces.negativeY, faces.positiveZ, faces.negativeZ});
}
int Texture::width() const noexcept { return state_ ? state_->width : 0; }
int Texture::height() const noexcept { return state_ ? state_->height : 0; }
int Texture::mipLevels() const noexcept { return state_ ? state_->levels : 0; }
bool Texture::isCubemap() const noexcept { return state_ && state_->target == GL_TEXTURE_CUBE_MAP; }
std::uint64_t Texture::revision() const noexcept { return state_ ? state_->revision : 0; }

bool Texture::hasTransparency(bool refresh) const
{
    if (refresh && state_ && !state_->id) state_->ensureResident();
    return state_ && state_->transparent;
}

void Texture::bind(unsigned int unit, const TextureSampling& sampling) const
{
    state_->ensureResident();
    glBindTexture(state_->target, state_->id);
    glBindSampler(unit, state_->sampler(sampling));
}

void GPUResourceManager::setBudget(std::uint64_t bytes)
{
    if (!glad_glGenTextures || !glGetString(GL_VERSION))
        throw std::logic_error("Create a Window before setting the texture budget");
    if (bytes && bytes < pool.used)
        throw std::invalid_argument("Budget below resident texture usage. Unload images or call trimTo first.");
    pool.budget = bytes;
    windowPresentation::setTextureCleanup(Texture::State::shutdown);
}

std::uint64_t GPUResourceManager::budget() noexcept { return pool.budget; }
std::uint64_t GPUResourceManager::usage() noexcept { return pool.used; }
std::uint64_t GPUResourceManager::residentCount() noexcept { return pool.count; }

std::uint64_t GPUResourceManager::sizeBytes(const Texture& texture) noexcept
{
    return texture.state_ ? texture.state_->bytes : 0;
}

bool GPUResourceManager::isResident(const Texture& texture) noexcept
{
    return texture.state_ && texture.state_->id;
}

void GPUResourceManager::load(const Texture& texture)
{
    if (!texture.state_) throw std::invalid_argument("Cannot load an empty texture slot");
    texture.state_->ensureResident();
}

bool GPUResourceManager::unload(const Texture& texture) noexcept
{
    return texture.state_ && texture.state_->release();
}

std::uint64_t GPUResourceManager::trimTo(std::uint64_t bytes)
{
    const auto initial = pool.used;
    if (initial <= bytes) return 0;

    std::vector<std::shared_ptr<Texture::State>> images;
    for (const auto& entry : Texture::State::cache()) {
        if (auto image = entry.second.lock(); image && image->id)
            images.push_back(std::move(image));
    }
    std::sort(images.begin(), images.end(), [](const auto& a, const auto& b) {
        return a->lastUse < b->lastUse;
    });
    for (const auto& image : images) {
        if (pool.used <= bytes) break;
        image->release();
    }
    return initial - pool.used;
}
