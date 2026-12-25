#include "private/dx11/device.hpp"
#include "private/dx11/resources.hpp"
#include "private/occlusion.hpp"
#include "builtinShaders.hpp"

#include <glm/gtc/packing.hpp>
#include <cstring>

namespace {
using dx::ComPtr;
using dx::check;
constexpr auto colorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

struct Color {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11ShaderResourceView> image;

    void allocate(int width, int height, UINT samples = 1)
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.ArraySize = desc.MipLevels = 1;
        desc.SampleDesc.Count = samples;
        desc.Format = colorFormat;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (samples == 1) desc.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
        check(dx::device()->CreateTexture2D(&desc, nullptr, &texture), "create HDR surface");
        check(dx::device()->CreateRenderTargetView(texture.Get(), nullptr, &target), "create color view");
        if (samples == 1)
            check(dx::device()->CreateShaderResourceView(texture.Get(), nullptr, &image), "create scene image");
    }
};

// Reduce only dirty tiles. Inlay uses bottom-left tile coordinates while
// D3D textures address rows from the top. Every MSAA sample must be covered.
const char* reduceSource = R"(
cbuffer Region : register(b0) { int2 first; int2 region; int2 size; };
#if SAMPLES > 1
Texture2DMS<float, SAMPLES> depth : register(t0);
#else
Texture2D<float> depth : register(t0);
#endif
RWStructuredBuffer<float> tiles : register(u0);
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    int2 index = int2(id.xy);
    if (any(index >= region)) return;
    int2 start = (first + index) * TILE;
    float farthest = 0;
    for (int y = start.y; y < min(size.y,start.y+TILE); ++y) {
        for (int x = start.x; x < min(size.x,start.x+TILE); ++x) {
            int2 pixel = int2(x,size.y-1-y);
#if SAMPLES > 1
            [unroll] for (int j=0;j<SAMPLES;++j) farthest = max(farthest,depth.Load(pixel,j));
#else
            farthest = max(farthest,depth.Load(int3(pixel,0)));
#endif
        }
    }
    tiles[index.y * region.x + index.x] = farthest;
})";

class DepthSource final : public HiZ::DepthSource {
public:
    DepthSource(int width, int height, int samples, ID3D11Texture2D* texture, ID3D11DepthStencilView* view)
        : size_(width, height), depth_(view)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Format = DXGI_FORMAT_R32_FLOAT;
        desc.ViewDimension = samples ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
        if (!samples) desc.Texture2D.MipLevels = 1;
        check(dx::device()->CreateShaderResourceView(texture, &desc, &image_), "create occlusion image");
        const auto defines = "#define SAMPLES " + std::to_string(samples) +
                             "\n#define TILE " + std::to_string(HiZ::tileSize) + "\n";
        shader_ = dx::computeShader(defines + reduceSource, "Occlusion depth reduction");
        constants_ = dx::buffer(D3D11_BIND_CONSTANT_BUFFER, 32);
        const auto tiles = [](int length) { return (length + HiZ::tileSize - 1) / HiZ::tileSize; };
        result_ = dx::storage(tiles(width) * tiles(height));
    }

    bool active() const override
    {
        if (!dx::context() || !dx::settings().depthTest || dx::settings().rasterMode != RasterMode::Fill)
            return false;
        ComPtr<ID3D11DepthStencilView> current;
        dx::context()->OMGetRenderTargets(0, nullptr, &current);
        return current.Get() == depth_.Get();
    }
    bool writesDepth() const override { return dx::settings().depthWrite; }

    void read(glm::ivec2 first, glm::ivec2 region, float* output) override
    {
        auto* ctx = dx::context();
        ComPtr<ID3D11RenderTargetView> color;
        ctx->OMGetRenderTargets(1, &color, nullptr);
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        const glm::ivec2 params[] = {first, region, size_, {0, 0}};
        ctx->UpdateSubresource(constants_.Get(), 0, nullptr, params, 0, 0);
        ctx->CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
        ctx->CSSetShader(shader_.Get(), nullptr, 0);
        ctx->CSSetShaderResources(0, 1, image_.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0, 1, result_.view.GetAddressOf(), nullptr);
        ctx->Dispatch((region.x + 7) / 8, (region.y + 7) / 8, 1);
        ID3D11UnorderedAccessView* empty = nullptr;
        ID3D11ShaderResourceView* none = nullptr;
        ctx->CSSetUnorderedAccessViews(0, 1, &empty, nullptr);
        ctx->CSSetShaderResources(0, 1, &none);
        ctx->CSSetShader(nullptr, nullptr, 0);
        ctx->OMSetRenderTargets(1, color.GetAddressOf(), depth_.Get());
        dx::readBuffer(result_.buffer.Get(), output, UINT(region.x * region.y * sizeof(float)));
    }

private:
    glm::ivec2 size_;
    ComPtr<ID3D11DepthStencilView> depth_;
    ComPtr<ID3D11ShaderResourceView> image_;
    ComPtr<ID3D11ComputeShader> shader_;
    ComPtr<ID3D11Buffer> constants_;
    dx::Storage result_;
};

class SceneTarget final : public windowPresentation::FrameTarget {
public:
    SceneTarget(int width, int height, const graphics::OutputSettings& settings)
        : width_(width), height_(height), settings_(settings)
    {
        resolved_.allocate(width, height);
        if (settings.samples) multisampled_.allocate(width, height, settings.samples);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.ArraySize = desc.MipLevels = 1;
        desc.SampleDesc.Count = settings.samples ? settings.samples : 1;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (settings.occlusion) desc.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> depth;
        check(dx::device()->CreateTexture2D(&desc, nullptr, &depth), "create scene depth");
        D3D11_DEPTH_STENCIL_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_D32_FLOAT;
        view.ViewDimension = settings.samples ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
        check(dx::device()->CreateDepthStencilView(depth.Get(), &view, &depth_), "view scene depth");
        if (settings.occlusion) {
            auto source = std::make_unique<DepthSource>(width, height, settings.samples, depth.Get(), depth_.Get());
            hierarchy_ = std::make_unique<HiZ>(width, height, std::move(source));
        }
        const float triangle[] = {-1,-1,0, 3,-1,0, -1,3,0};
        vertices_ = dx::buffer(D3D11_BIND_VERTEX_BUFFER, sizeof(triangle), triangle);
        using namespace builtinShaders;
        output_ = graphics::device().compile(outputVertex, outputFragment, "Display pass", {}, {}, true);
        if (settings.bloom.enabled) {
            horizontal_.allocate(halfWidth_, halfHeight_);
            vertical_.allocate(halfWidth_, halfHeight_);
            blur_ = graphics::device().compile(outputVertex, bloomFragment, "Bloom pass", {}, {}, true);
        }
    }

    bool matches(int width, int height, const graphics::OutputSettings& settings) const
    {
        return width == width_ && height == height_ && settings.samples == settings_.samples &&
               settings.bloom.enabled == settings_.bloom.enabled && settings.occlusion == settings_.occlusion;
    }
    void updateSettings(const graphics::OutputSettings& settings)
    {
        if (hierarchy_) hierarchy_->clear();
        settings_ = settings;
    }
    bool linearColor() const noexcept override { return settings_.hdr.enabled || settings_.bloom.enabled; }

    void bind() const override
    {
        const auto& scene = settings_.samples ? multisampled_ : resolved_;
        dx::context()->OMSetRenderTargets(1, scene.target.GetAddressOf(), depth_.Get());
        HiZ::select(hierarchy_.get());
    }

    void finish() const override
    {
        auto* ctx = dx::context();
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        if (settings_.samples)
            ctx->ResolveSubresource(resolved_.texture.Get(), 0, multisampled_.texture.Get(), 0, colorFormat);
        GraphicsSettings state;
        state.depthTest = state.depthWrite = false;
        dx::bindState(state);
        UINT stride = 3 * sizeof(float), offset = 0;
        ctx->IASetVertexBuffers(0, 1, vertices_.GetAddressOf(), &stride, &offset);
        const auto& bloom = settings_.bloom;
        if (bloom.enabled && bloom.intensity > 0) {
            D3D11_VIEWPORT saved{};
            UINT count = 1;
            ctx->RSGetViewports(&count, &saved);
            D3D11_VIEWPORT half{0, 0, float(halfWidth_), float(halfHeight_), 0, 1};
            ctx->RSSetViewports(1, &half);
            const auto& blur = static_cast<const dx::Program&>(*blur_);
            ctx->OMSetRenderTargets(1, horizontal_.target.GetAddressOf(), nullptr);
            blur.set("stepUV", glm::vec2(bloom.radius / halfWidth_, 0));
            blur.set("threshold", bloom.threshold);
            draw(blur, resolved_);
            ctx->OMSetRenderTargets(1, vertical_.target.GetAddressOf(), nullptr);
            blur.set("stepUV", glm::vec2(0, bloom.radius / halfHeight_));
            blur.set("threshold", 0.0f);
            draw(blur, horizontal_);
            ctx->RSSetViewports(1, &saved);
        }
        dx::bindDisplay();
        const auto& shader = static_cast<const dx::Program&>(*output_);
        shader.set("outputGamma", settings_.gamma);
        shader.set("exposure", settings_.hdr.enabled ? settings_.hdr.exposure : (bloom.enabled ? 1.0f : 0.0f));
        shader.set("bloomIntensity", bloom.enabled ? bloom.intensity : 0.0f);
        draw(shader, resolved_);
    }

private:
    void draw(const dx::Program& shader, const Color& source) const
    {
        for (const auto& [name, slot] : shader.stages[1].resources) {
            const auto& image = name == "bloomTexture" ? vertical_ : source;
            dx::bindResource(dx::Stage::Pixel, slot, image.image.Get(), dx::sampler({}));
        }
        shader.bind();
        dx::context()->Draw(3, 0);
        dx::clearResources();
    }
    int width_, height_;
    int halfWidth_ = (width_ + 1) / 2;
    int halfHeight_ = (height_ + 1) / 2;
    graphics::OutputSettings settings_;
    Color resolved_, multisampled_, horizontal_, vertical_;
    ComPtr<ID3D11DepthStencilView> depth_;
    ComPtr<ID3D11Buffer> vertices_;
    graphics::Handle<graphics::Program> output_, blur_;
    std::unique_ptr<HiZ> hierarchy_;
};
}

bool graphics::Direct3D11::supportsSamples(int samples)
{
    for (auto format : {colorFormat, DXGI_FORMAT_D32_FLOAT}) {
        UINT quality = 0;
        if (FAILED(dx::device()->CheckMultisampleQualityLevels(format, samples, &quality)) || !quality) return false;
    }
    return true;
}

void graphics::Direct3D11::prepareTarget(std::unique_ptr<windowPresentation::FrameTarget>& target,
                                        int width, int height, const OutputSettings& output)
{
    auto* scene = dynamic_cast<SceneTarget*>(target.get());
    if (scene && scene->matches(width, height, output)) scene->updateSettings(output);
    else target = std::make_unique<SceneTarget>(width, height, output);
}

std::vector<unsigned char> graphics::Direct3D11::readPixels(int x, int y, int width, int height)
{
    auto* ctx = dx::context();
    ComPtr<ID3D11RenderTargetView> view;
    ctx->OMGetRenderTargets(1, &view, nullptr);
    if (!view) throw std::logic_error("No active color target");
    ComPtr<ID3D11Resource> resource;
    view->GetResource(&resource);
    ComPtr<ID3D11Texture2D> source;
    check(resource.As(&source), "access color target");
    D3D11_TEXTURE2D_DESC desc{};
    source->GetDesc(&desc);
    if (x > int(desc.Width) - width || y > int(desc.Height) - height)
        throw std::out_of_range("Pixel region outside the frame");
    if (desc.SampleDesc.Count > 1) {
        desc.SampleDesc = {1, 0};
        ComPtr<ID3D11Texture2D> resolved;
        check(dx::device()->CreateTexture2D(&desc, nullptr, &resolved), "allocate readback resolve");
        ctx->ResolveSubresource(resolved.Get(), 0, source.Get(), 0, desc.Format);
        source = std::move(resolved);
    }
    const UINT top = desc.Height - y - height;
    desc.Width = width;
    desc.Height = height;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = desc.BindFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    check(dx::device()->CreateTexture2D(&desc, nullptr, &staging), "allocate readback");
    D3D11_BOX box{UINT(x), top, 0, UINT(x + width), top + height, 1};
    ctx->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source.Get(), 0, &box);
    std::vector<unsigned char> pixels(std::size_t(width) * height * 4);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read pixels");
    for (int row = 0; row < height; ++row) {
        const auto* src = static_cast<const unsigned char*>(mapped.pData) + (height - 1 - row) * mapped.RowPitch;
        auto* dst = pixels.data() + row * width * 4;
        if (desc.Format == colorFormat) {
            const auto* halves = reinterpret_cast<const std::uint16_t*>(src);
            for (int i = 0; i < 4 * width; ++i) {
                const auto value = glm::unpackHalf1x16(halves[i]);
                dst[i] = static_cast<unsigned char>(value > 0 ? glm::min(value, 1.0f) * 255 + 0.5f : 0);
            }
        } else {
            std::memcpy(dst, src, width * 4);
        }
    }
    ctx->Unmap(staging.Get(), 0);
    return pixels;
}
