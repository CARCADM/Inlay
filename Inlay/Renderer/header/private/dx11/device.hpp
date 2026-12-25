#pragma once

#include "private/backend.hpp"

namespace graphics {
class Direct3D11 final : public Device {
public:
    bool available() noexcept override;
    GraphicsSettings settings() override;
    void apply(const GraphicsSettings& settings) override;
    std::vector<unsigned char> readPixels(int x, int y, int width, int height) override;
    bool supportsSamples(int samples) override;
    void prepareTarget(std::unique_ptr<windowPresentation::FrameTarget>& target,
                       int width, int height, const OutputSettings& output) override;
    Handle<Geometry> uploadGeometry(const std::vector<Vertex>& vertices,
                                    const std::vector<unsigned>& indices,
                                    const std::vector<Influence>& influences, std::size_t joints) override;
    int maximumImageSize(bool cube) override;
    // RGBA8 faces, bottom row first for 2D images.
    Handle<Image> uploadImage(int width, int height, int levels, bool cube,
                              const std::array<const unsigned char*, 6>& faces, const std::string& label) override;
    void bindImage(Image& image, unsigned unit, const TextureSampling& sampling) override;
    Handle<Program> compile(const std::string& vertex, const std::string& fragment,
                            const std::string& label, const std::string& geometry = {},
                            const std::string& compute = {}, bool sislSource = false) override;
    void setCacheEnabled(bool enabled) override;
    bool cacheEnabled() override;
    bool loadedFromCache(const Program& program) noexcept override;
    bool samplesSurface(const Program& program, bool cube) override;
    std::vector<float> dispatch(const Program& program, const std::vector<float>& data,
                                unsigned groupsX, unsigned groupsY, unsigned groupsZ) override;
    std::size_t maximumLights() override;
    void uploadLights(Handle<LightBuffer>& buffer, const std::vector<LightRecord>& records) override;
    int maximumShadowLayers() override;
    Handle<ShadowMap> createShadowMap(int resolution, int layers) override;
    // The pass borrows both inputs and restores the previous target on destruction.
    Handle<ShadowPass> beginShadows(ShadowMap& map, const Program& program) override;
    void beginLayer(ShadowPass& pass, int layer, const glm::mat4& viewProjection) override;
    void drawCaster(const ShadowPass& pass, const MeshDraw& draw, const Material& material,
                    const glm::mat4& model, const UVRegion& region) override;
    void drawSurface(const MeshDraw& draw, const SurfaceDraw& surface, const Program& program,
                     const SceneLights* lights, ShadowMap* shadows) override;
};
}
