#include "texture.hpp"

#include "assets.hpp"
#include "private/backend.hpp"
#include "windowpresentation.hpp"

#include <array>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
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

std::vector<stbi_uc> readBytes(const std::filesystem::path& path)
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

    return bytes;
}

Image decodeImage(const std::vector<stbi_uc>& bytes, const std::string& filename,
                  int maximumSize, std::size_t faces, ImageLayout& layout)
{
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

}

struct Texture::State {
    using Paths = std::vector<std::filesystem::path>;

    static auto& cache()
    {
        static std::map<Paths, std::weak_ptr<State>> images;
        return images;
    }

    std::uint64_t bytes = 0;
    std::uint64_t lastUse = 0;
    std::uint64_t revision = 0;
    Paths paths;
    std::vector<stbi_uc> encoded;
    graphics::Handle<graphics::Image> gpu;
    bool cube;
    int width = 0, height = 0, levels = 0;
    bool transparent = false;

    explicit State(bool cube) : cube(cube) {}
    ~State()
    {
        if (!paths.empty()) cache().erase(paths);
        release();
    }

    bool release() noexcept
    {
        if (!gpu) return false;
        gpu.reset();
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

    static Texture load(bool cube, std::initializer_list<std::string> filenames)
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
        auto state = std::make_shared<State>(cube);
        state->paths = std::move(paths);
        state->ensureResident();
        cache()[state->paths] = state;
        return Texture(std::move(state));
    }

    void ensureResident()
    {
        if (!gpu) upload();
        lastUse = ++pool.clock;
    }

    void upload()
    {
        if (!graphics::device().available())
            throw std::runtime_error("Create a Window before loading textures");
        const int maximumSize = graphics::device().maximumImageSize(cube);
        bool hasAlpha = false;
        ImageLayout layout;
        std::vector<Image> images;
        images.reserve(paths.size());
        const auto faces = cube ? 6u : 1u;
        for (unsigned i = 0; i < faces; ++i) {
            const auto& path = paths[i];
            const auto file = encoded.empty() ? readBytes(path) : std::vector<stbi_uc>{};
            images.push_back(decodeImage(encoded.empty() ? file : encoded, path.u8string(),
                                         maximumSize, faces, layout));
            hasAlpha |= images.back().transparent;
        }
        std::array<const unsigned char*, 6> pixelsByFace{};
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
            pixelsByFace[i] = image.pixels.get();
        }
        // Publish only a complete image. A failed retry retains the prior signature and metadata.
        gpu = graphics::device().uploadImage(layout.width, layout.height, layout.levels, cube,
                                    pixelsByFace, paths.front().u8string());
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
Texture Texture::embedded(const std::string& model, unsigned index,
                          const unsigned char* data, unsigned length)
{
    if (!data || !length || length > std::numeric_limits<int>::max())
        throw std::runtime_error("Invalid embedded texture in " + model);
    // Two elements distinguish model images from file and cubemap cache keys.
    State::Paths key{Assets::resolve(model), std::to_string(index)};
    auto& cache = State::cache();
    auto state = cache[key].lock();
    if (!state) {
        state = std::make_shared<State>(false);
        state->paths = key;
        state->encoded.assign(data, data + length);
        cache[key] = state;
    }
    state->ensureResident();
    return Texture(std::move(state));
}

Texture Texture::load2D(const std::string& filename) { return State::load(false, {filename}); }
Texture Texture::loadCubemap(const CubemapFaces& faces)
{
    return State::load(true, {faces.positiveX, faces.negativeX,
        faces.positiveY, faces.negativeY, faces.positiveZ, faces.negativeZ});
}
int Texture::width() const noexcept { return state_ ? state_->width : 0; }
int Texture::height() const noexcept { return state_ ? state_->height : 0; }
int Texture::mipLevels() const noexcept { return state_ ? state_->levels : 0; }
bool Texture::isCubemap() const noexcept { return state_ && state_->cube; }
std::uint64_t Texture::revision() const noexcept { return state_ ? state_->revision : 0; }

bool Texture::hasTransparency(bool refresh) const
{
    if (refresh && state_ && !state_->gpu) state_->ensureResident();
    return state_ && state_->transparent;
}

void Texture::bind(unsigned int unit, const TextureSampling& sampling) const
{
    state_->ensureResident();
    graphics::device().bindImage(*state_->gpu, unit, sampling);
}

void GPUResourceManager::setBudget(std::uint64_t bytes)
{
    if (!graphics::device().available())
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
    return texture.state_ && texture.state_->gpu;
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
        if (auto image = entry.second.lock(); image && image->gpu)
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

void TextureAccess::bind(const TextureBinding& slot, unsigned unit)
{
    slot.image.bind(unit, slot.sampling);
}
