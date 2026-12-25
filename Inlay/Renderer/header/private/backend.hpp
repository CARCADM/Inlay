#pragma once

#include "core.hpp"
#include "transform.hpp"
#include "windowpresentation.hpp"

#include <glm/glm.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct Lighting;
struct Material;
struct TextureSampling;
struct TextureBinding;
struct UVRegion;

// Private, process-wide graphics interface. All calls run on the window thread.
// Draw parameters are borrowed for the duration of a single call. Matrices use
// Inlay clip space (-w..w on all axes), with depth increasing away from the eye.
struct TextureAccess {
    static void bind(const TextureBinding& slot, unsigned unit);
};

namespace graphics {
// The device is fixed before allocation. Every resource therefore belongs to
// that implementation, including objects retained across window switches.
struct Geometry { virtual ~Geometry() = default; };
struct Image { virtual ~Image() = default; };
struct Program { virtual ~Program() = default; };
struct LightBuffer { virtual ~LightBuffer() = default; };
struct ShadowMap { virtual ~ShadowMap() = default; };
struct ShadowPass { virtual ~ShadowPass() = default; };

template<class T>
using Handle = std::unique_ptr<T>;

struct OutputSettings {
    int samples = 0;
    bool occlusion = false;
    float gamma = 1.0f;
    HDRSettings hdr;
    BloomSettings bloom;
};

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    Vector2 uv;
};

struct Influence {
    glm::uvec4 joints{0};
    glm::vec4 weights{0};
};

struct MeshDraw {
    Geometry& geometry;
    const std::vector<glm::mat4>& palette;
    std::uint64_t pose;
};

// Fully resolved per-draw inputs. The backend never needs to traverse the scene,
// advance sprite playback or call back into Renderer::draw().
struct SurfaceDraw {
    const Material& material;
    const Lighting& lighting;
    const Transform& transform;
    const UVRegion& uv;
    const glm::mat4& viewProjection;
    const glm::vec3& cameraPosition;
    bool transparent;
    bool skybox;
};

struct alignas(16) LightRecord {
    glm::vec4 positionType;
    glm::vec4 directionRange;
    glm::vec4 colorIntensity;
    glm::vec4 spotCosines;
    glm::vec4 shadowSettings{0};
    glm::mat4 shadowMatrix{1};
};

struct SceneLights {
    const LightBuffer& buffer;
    const std::vector<LightRecord>& records;
    glm::vec3 ambient;
};

class Device {
public:
    virtual ~Device() = default;
    virtual bool available() noexcept = 0;
    virtual GraphicsSettings settings() = 0;
    virtual void apply(const GraphicsSettings& settings) = 0;
    virtual std::vector<unsigned char> readPixels(int x, int y, int width, int height) = 0;
    virtual bool supportsSamples(int samples) = 0;
    virtual void prepareTarget(std::unique_ptr<windowPresentation::FrameTarget>& target,
                               int width, int height, const OutputSettings& output) = 0;
    virtual Handle<Geometry> uploadGeometry(const std::vector<Vertex>& vertices,
                                            const std::vector<unsigned>& indices,
                                            const std::vector<Influence>& influences, std::size_t joints) = 0;
    virtual int maximumImageSize(bool cube) = 0;
    // RGBA8 faces, bottom row first for 2D images.
    virtual Handle<Image> uploadImage(int width, int height, int levels, bool cube,
                                      const std::array<const unsigned char*, 6>& faces, const std::string& label) = 0;
    virtual void bindImage(Image& image, unsigned unit, const TextureSampling& sampling) = 0;
    virtual Handle<Program> compile(const std::string& vertex, const std::string& fragment,
                                    const std::string& label, const std::string& geometry = {},
                                    const std::string& compute = {}, bool sislSource = false) = 0;
    virtual void setCacheEnabled(bool enabled) = 0;
    virtual bool cacheEnabled() = 0;
    virtual bool loadedFromCache(const Program& program) noexcept = 0;
    virtual bool samplesSurface(const Program& program, bool cube) = 0;
    virtual std::vector<float> dispatch(const Program& program, const std::vector<float>& data,
                                        unsigned groupsX, unsigned groupsY, unsigned groupsZ) = 0;
    virtual std::size_t maximumLights() = 0;
    virtual void uploadLights(Handle<LightBuffer>& buffer, const std::vector<LightRecord>& records) = 0;
    virtual int maximumShadowLayers() = 0;
    virtual Handle<ShadowMap> createShadowMap(int resolution, int layers) = 0;
    // The pass borrows both inputs and restores the previous target on destruction.
    virtual Handle<ShadowPass> beginShadows(ShadowMap& map, const Program& program) = 0;
    virtual void beginLayer(ShadowPass& pass, int layer, const glm::mat4& viewProjection) = 0;
    virtual void drawCaster(const ShadowPass& pass, const MeshDraw& draw, const Material& material,
                            const glm::mat4& model, const UVRegion& region) = 0;
    virtual void drawSurface(const MeshDraw& draw, const SurfaceDraw& surface, const Program& program,
                             const SceneLights* lights, ShadowMap* shadows) = 0;
};

Device& device();
}
