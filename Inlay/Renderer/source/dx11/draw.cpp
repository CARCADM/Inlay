#include "private/dx11/device.hpp"
#include "private/dx11/resources.hpp"
#include "renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using dx::ComPtr;

struct Layers final : graphics::ShadowMap {
    int resolution;
    ComPtr<ID3D11ShaderResourceView> texture;
    std::vector<ComPtr<ID3D11DepthStencilView>> depth;
    ComPtr<ID3D11Texture2D> directional;
    ComPtr<ID3D11ShaderResourceView> directionalView;
    int copiedLayer = -1;

    // Legacy shaders sample a Texture2D. A slice of a DX11 array still has
    // Texture2DArray type, so copy only the requested directional layer.
    void copyDirectional(int layer)
    {
        if (copiedLayer == layer) return;
        if (!directional) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = desc.Height = resolution;
            desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
            desc.Format = DXGI_FORMAT_R32_FLOAT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> image;
            dx::check(dx::device()->CreateTexture2D(&desc, nullptr, &image), "allocate directional shadow");
            dx::check(dx::device()->CreateShaderResourceView(image.Get(), nullptr, &directionalView),
                      "view directional shadow");
            directional = std::move(image);
        }
        ComPtr<ID3D11Resource> source;
        texture->GetResource(&source);
        dx::context()->CopySubresourceRegion(directional.Get(), 0, 0, 0, 0, source.Get(), layer, nullptr);
        copiedLayer = layer;
    }
};

struct DepthPass final : graphics::ShadowPass {
    Layers& map;
    const dx::Program& shader;
    ComPtr<ID3D11RenderTargetView> color;
    ComPtr<ID3D11DepthStencilView> depth;
    D3D11_VIEWPORT viewport{};

    DepthPass(Layers& map, const dx::Program& shader) : map(map), shader(shader)
    {
        UINT count = 1;
        dx::context()->OMGetRenderTargets(1, &color, &depth);
        dx::context()->RSGetViewports(&count, &viewport);
    }
    ~DepthPass() override
    {
        dx::context()->OMSetRenderTargets(1, color.GetAddressOf(), depth.Get());
        dx::context()->RSSetViewports(1, &viewport);
    }
};

struct ScopedResources {
    ~ScopedResources() { dx::clearResources(); }
};

void bindImages(const dx::Program& shader, const Material& material, const UVRegion& uv,
                const graphics::SceneLights* scene = nullptr, Layers* shadows = nullptr)
{
    shader.set("uvOffset", uv.offset);
    shader.set("uvScale", uv.scale);
    shader.set("hasTexture2D", material.texture2D.image.valid());
    shader.set("hasCubemap", material.cubemap.image.valid());
    shader.set("hasNormalMap", material.normalMap.image.valid());
    shader.set("hasMetallicMap", material.metallicMap.image.valid());
    shader.set("hasRoughnessMap", material.roughnessMap.image.valid());
    shader.set("hasOcclusionMap", material.occlusionMap.image.valid());
    shader.set("hasEmissiveMap", material.emissiveMap.image.valid());
    for (unsigned i = 0; i < 3; ++i) {
        const auto stage = static_cast<dx::Stage>(i);
        for (const auto& [name, slot] : shader.stages[i].resources) {
            const TextureBinding* image = nullptr;
            if (name == "surfaceTexture") image = &material.texture2D;
            else if (name == "surfaceCubemap") image = &material.cubemap;
            else if (name == "normalMap") image = &material.normalMap;
            else if (name == "metallicMap") image = &material.metallicMap;
            else if (name == "roughnessMap") image = &material.roughnessMap;
            else if (name == "occlusionMap") image = &material.occlusionMap;
            else if (name == "emissiveMap") image = &material.emissiveMap;
            else if (name == "shadowMaps" && shadows)
                dx::bindResource(stage, slot, shadows->texture.Get(), dx::sampler({}));
            else if (name == "directionalShadowMap" && shadows && shadows->copiedLayer >= 0) {
                TextureSampling sampling;
                sampling.minFilter = sampling.magFilter = TextureFilter::Nearest;
                dx::bindResource(stage, slot, shadows->directionalView.Get(), dx::sampler(sampling));
            } else if ((name == "SceneLights" || name == "lights") && scene)
                dx::bindResource(stage, slot, static_cast<const dx::Lights&>(scene->buffer).view.Get(), nullptr);
            if (image && image->image.valid()) TextureAccess::bind(*image, i * 16 + slot);
        }
    }
}

void setLighting(const dx::Program& shader, const graphics::SceneLights* scene, Layers* shadows)
{
    const int count = scene ? int(scene->records.size()) : -1;
    const int limit = shader.legacyLimit ? std::min(count, shader.legacyLimit) : count;
    shader.set("sceneLightCount", limit);
    shader.set("receiveShadows", shadows != nullptr);
    shader.set("shadowLightIndex", -1);
    if (limit <= 0) return;
    const auto& records = scene->records;
    if (shader.legacyLimit) {
        using Record = graphics::LightRecord;
        const auto setArray = [&](const char* name, glm::vec4 Record::*member) {
            if (!shader.uses(name)) return;
            std::array<glm::vec4, SceneLighting::legacyLightCount> values{};
            for (int i = 0; i < limit; ++i)
                values[i] = member ? records[i].*member : glm::vec4(0);
            shader.set(name, values);
        };
        setArray("sceneLightPositionType", &Record::positionType);
        setArray("sceneLightDirectionRange", &Record::directionRange);
        setArray("sceneLightColorIntensity", &Record::colorIntensity);
        setArray("sceneLightSpotCosines", &Record::spotCosines);
        setArray("shadowSettings", shadows ? &Record::shadowSettings : nullptr);
        if (shader.uses("shadowMatrices")) {
            std::array<glm::mat4, SceneLighting::legacyLightCount> matrices{};
            for (int i = 0; i < limit; ++i) matrices[i] = records[i].shadowMatrix;
            shader.set("shadowMatrices", matrices);
        }
    }
    if (!shadows || !shader.uses("directionalShadowMap")) return;
    for (int i = 0; i < limit; ++i) {
        const auto& record = records[i];
        if (record.positionType.w == float(LightType::Directional) && record.shadowSettings.x > 0) {
            shader.set("shadowLightIndex", i);
            shader.set("shadowViewProjection", record.shadowMatrix);
            shadows->copyDirectional(int(record.shadowSettings.x) - 1);
            return;
        }
    }
}

void setSurface(const dx::Program& shader, const graphics::SurfaceDraw& surface)
{
    const auto model = surface.transform.matrix();
    shader.set("model", model);
    shader.set("viewProjection", surface.viewProjection);
    if (shader.uses("normalMatrix")) {
        // HLSL constant buffers align each matrix column to a 16-byte register.
        glm::vec4 columns[3];
        const auto scale = surface.transform.scale.toGlm();
        for (int axis = 0; axis < 3; ++axis) {
            if (!scale[axis] || !std::isfinite(1.0f / scale[axis]))
                throw std::invalid_argument("Lit mesh scale must have a finite inverse");
            columns[axis] = glm::vec4(glm::vec3(model[axis]) / scale[axis] / scale[axis], 0);
        }
        shader.set("normalMatrix", columns);
    }
    shader.set("linearOutput", windowPresentation::linearColor());
    shader.set("cameraPosition", surface.cameraPosition);
    shader.set("lightDirection", surface.lighting.direction);
    shader.set("lightColor", surface.lighting.color);
    shader.set("lightAmbientColor", surface.lighting.ambientColor);
    const auto& material = surface.material;
    shader.set("baseColor", material.baseColor);
    shader.set("ambientColor", material.ambientColor);
    shader.set("diffuseColor", material.diffuseColor);
    shader.set("specularColor", material.specularColor);
    shader.set("shininess", material.shininess);
    shader.set("opacity", material.opacity);
    shader.set("alphaCutoff", material.alphaCutoff);
    shader.set("emissiveColor", material.emissiveColor);
    shader.set("emissiveStrength", material.emissiveStrength);
    shader.set("normalScale", material.normalScale);
    shader.set("packedMetalRough", material.packedMetalRough);
    shader.set("ignoreTextureAlpha", material.ignoreTextureAlpha);
    shader.set("metallic", material.metallic);
    shader.set("roughness", material.roughness);
    shader.set("ambientOcclusion", material.ambientOcclusion);
}
}

namespace graphics {
int Direct3D11::maximumShadowLayers() { return D3D11_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION; }

Handle<ShadowMap> Direct3D11::createShadowMap(int size, int layers)
{
    auto map = std::make_unique<Layers>();
    map->resolution = size;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = size;
    desc.ArraySize = layers;
    desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R32_TYPELESS;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> texture;
    dx::check(dx::device()->CreateTexture2D(&desc, nullptr, &texture), "allocate shadow layers");
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_R32_FLOAT;
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray.MipLevels = 1;
    view.Texture2DArray.ArraySize = layers;
    dx::check(dx::device()->CreateShaderResourceView(texture.Get(), &view, &map->texture), "view shadow layers");
    map->depth.resize(layers);
    D3D11_DEPTH_STENCIL_VIEW_DESC depth{};
    depth.Format = DXGI_FORMAT_D32_FLOAT;
    depth.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
    depth.Texture2DArray.ArraySize = 1;
    for (int i = 0; i < layers; ++i) {
        depth.Texture2DArray.FirstArraySlice = i;
        dx::check(dx::device()->CreateDepthStencilView(texture.Get(), &depth, &map->depth[i]), "view shadow depth");
    }
    return map;
}

Handle<ShadowPass> Direct3D11::beginShadows(ShadowMap& target, const Program& program)
{
    auto& map = static_cast<Layers&>(target);
    auto pass = std::make_unique<DepthPass>(map, static_cast<const dx::Program&>(program));
    dx::bindState({});
    const float size = float(map.resolution);
    D3D11_VIEWPORT viewport{0, 0, size, size, 0, 1};
    dx::context()->RSSetViewports(1, &viewport);
    return pass;
}

void Direct3D11::beginLayer(ShadowPass& target, int layer, const glm::mat4& viewProjection)
{
    auto& pass = static_cast<DepthPass&>(target);
    if (pass.map.copiedLayer == layer) pass.map.copiedLayer = -1;
    auto* depth = pass.map.depth.at(layer).Get();
    dx::context()->OMSetRenderTargets(0, nullptr, depth);
    dx::context()->ClearDepthStencilView(depth, D3D11_CLEAR_DEPTH, 1, 0);
    pass.shader.set("viewProjection", viewProjection);
}

void Direct3D11::drawCaster(const ShadowPass& target, const MeshDraw& draw, const Material& material,
                           const glm::mat4& model, const UVRegion& region)
{
    const auto& shader = static_cast<const DepthPass&>(target).shader;
    ScopedResources release;
    shader.set("model", model);
    shader.set("alphaCutoff", material.alphaCutoff);
    if (material.alphaCutoff > 0) {
        shader.set("opacity", material.opacity);
        bindImages(shader, material, region);
    }
    shader.bind();
    dx::drawGeometry(draw);
}

void Direct3D11::drawSurface(const MeshDraw& draw, const SurfaceDraw& surface, const Program& program,
                            const SceneLights* scene, ShadowMap* shadows)
{
    const auto& shader = static_cast<const dx::Program&>(program);
    ScopedResources release;
    setSurface(shader, surface);
    shader.set("sceneAmbientColor", scene ? scene->ambient : surface.lighting.ambientColor);
    setLighting(shader, scene, static_cast<Layers*>(shadows));
    bindImages(shader, surface.material, surface.uv, scene, static_cast<Layers*>(shadows));
    GraphicsSettings state = dx::settings();
    if (surface.skybox) {
        state = {};
        state.depthTest = state.depthWrite = false;
    }
    dx::bindState(state, surface.transparent);
    shader.bind();
    dx::drawGeometry(draw);
}
}
