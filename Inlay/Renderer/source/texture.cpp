#include "texture.hpp"

#include "assets.hpp"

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
struct Image {
    int width = 0;
    int height = 0;
    bool transparent = false;
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{nullptr, stbi_image_free};
};

Image readImage(const std::filesystem::path& path, GLint maximumSize)
{
    const auto filename = path.u8string();

    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Could not open texture '" + path.string() + "'");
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
    if (image.width > maximumSize || image.height > maximumSize)
        throw std::runtime_error("Texture exceeds graphics device size limit: '" + filename + "'");
    image.pixels.reset(stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                           &image.width, &image.height, &channels, STBI_rgb_alpha));
    if (!image.pixels) {
        const char* reason = stbi_failure_reason();
        throw std::runtime_error("Could not decode texture '" + filename + "': " +
                                 (reason ? reason : "unknown image error"));
    }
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
        for (const auto& sampler : samplers) glDeleteSamplers(1, &sampler.second);
        if (id) glDeleteTextures(1, &id);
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
        if (!glad_glGenTextures || !glGetString(GL_VERSION))
            throw std::runtime_error("Create a Window before loading textures");
        // One resolved path identifies a 2D image. Six ordered paths identify a cubemap.
        Paths paths;
        for (const auto& name : filenames) paths.push_back(Assets::resolve(name));
        const auto found = cache().find(paths);
        if (found != cache().end()) {
            if (auto shared = found->second.lock()) return Texture(std::move(shared));
        }
        const bool cube = target == GL_TEXTURE_CUBE_MAP;
        GLint maximumSize = 0;
        glGetIntegerv(cube ? GL_MAX_CUBE_MAP_TEXTURE_SIZE : GL_MAX_TEXTURE_SIZE, &maximumSize);
        auto state = std::make_shared<State>(target);
        std::vector<Image> images;
        for (const auto& path : paths) {
            auto image = readImage(path, maximumSize);
            if (cube && (image.width != image.height ||
                         (!images.empty() && image.width != images.front().width)))
                throw std::invalid_argument("Cubemap faces must be equally sized squares: '" + path.u8string() + "'");
            state->transparent |= image.transparent;
            images.push_back(std::move(image));
        }
        state->width = images.front().width;
        state->height = images.front().height;
        for (int size = std::max(state->width, state->height); size > 0; size /= 2)
            ++state->levels;

        GLint previous = 0;
        glGetIntegerv(cube ? GL_TEXTURE_BINDING_CUBE_MAP : GL_TEXTURE_BINDING_2D, &previous);
        glGenTextures(1, &state->id);
        if (!state->id) throw std::runtime_error("Could not allocate texture '" + *filenames.begin() + "'");
        glBindTexture(target, state->id);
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
                                 state->levels - 1, GL_TEXTURE_WIDTH, &generatedWidth);
        glBindTexture(target, static_cast<GLuint>(previous));
        if (generatedWidth != 1)
            throw std::runtime_error("Could not upload texture or generate mipmaps for '" + *filenames.begin() + "'");
        state->paths = std::move(paths);
        cache()[state->paths] = state;
        return Texture(std::move(state));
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
bool Texture::hasTransparency() const noexcept { return state_ && state_->transparent; }

void Texture::bind(unsigned int unit, const TextureSampling& sampling) const
{
    glBindTexture(state_->target, state_->id);
    glBindSampler(unit, state_->sampler(sampling));
}
