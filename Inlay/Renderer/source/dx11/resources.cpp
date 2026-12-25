#include "private/dx11/resources.hpp"
#include "private/dx11/device.hpp"

#include <algorithm>
#include <cstring>
#include <map>
#include <tuple>

namespace dx {
namespace {
using SamplerKey = std::tuple<TextureWrap, TextureWrap, TextureWrap, TextureFilter, TextureFilter, MipmapFilter>;

struct Pipeline {
    GraphicsSettings settings;
    ComPtr<ID3D11RasterizerState> raster[8];
    ComPtr<ID3D11DepthStencilState> depth[8];
    ComPtr<ID3D11BlendState> blend;
    std::map<SamplerKey, ComPtr<ID3D11SamplerState>> samplers;
    ComPtr<ID3D11ComputeShader> skin;
};

Pipeline& pipeline()
{
    static Pipeline state;
    windowPresentation::setDeviceCleanup([] { state = {}; });
    return state;
}

D3D11_TEXTURE_ADDRESS_MODE address(TextureWrap wrap)
{
    if (wrap == TextureWrap::Repeat) return D3D11_TEXTURE_ADDRESS_WRAP;
    if (wrap == TextureWrap::MirroredRepeat) return D3D11_TEXTURE_ADDRESS_MIRROR;
    return D3D11_TEXTURE_ADDRESS_CLAMP;
}

ComPtr<ID3D11ShaderResourceView> structured(const void* data, UINT count, UINT stride)
{
    auto source = buffer(D3D11_BIND_SHADER_RESOURCE, std::size_t(count) * stride, data, stride);
    ComPtr<ID3D11ShaderResourceView> view;
    check(device()->CreateShaderResourceView(source.Get(), nullptr, &view), "create structured resource");
    return view;
}

struct Geometry final : graphics::Geometry {
    ComPtr<ID3D11Buffer> vertices, indices, palette;
    ComPtr<ID3D11ShaderResourceView> rest, weights, bones;
    ComPtr<ID3D11UnorderedAccessView> output;
    UINT vertexCount = 0;
    UINT indexCount = 0;
    std::uint64_t pose = 0;
};

struct Image final : graphics::Image {
    ComPtr<ID3D11ShaderResourceView> view;
};

// The raw output can also serve as an indexed vertex stream. Cofactors
// transform normals by the inverse transpose, including reflected bones.
const char* skinSource = R"(
struct Vertex { float3 p; float3 n; float2 uv; };
struct Influence { uint4 joints; float4 weights; };
StructuredBuffer<Vertex> rest : register(t0);
StructuredBuffer<Influence> influences : register(t1);
StructuredBuffer<float4x4> palette : register(t2);
RWByteAddressBuffer outputVertices : register(u0);
[numthreads(128,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint count, stride;
    rest.GetDimensions(count, stride);
    for (uint i = id.x; i < count; i += 65535u * 128u) {
        Influence inf = influences[i];
        float4x4 skin = 0;
        [unroll] for (int j = 0; j < 4; ++j)
            skin += palette[inf.joints[j]] * inf.weights[j];
        Vertex v = rest[i];
        float3 p = mul(skin, float4(v.p,1)).xyz;
        float3x3 m = (float3x3)skin;
        float d = determinant(m);
        if (abs(d) > 1e-10) {
            float3x3 c = float3x3(cross(m[1],m[2]), cross(m[2],m[0]), cross(m[0],m[1]));
            v.n = normalize(mul(c,v.n) * sign(d));
        }
        outputVertices.Store3(i*32, asuint(p));
        outputVertices.Store3(i*32+12, asuint(v.n));
        outputVertices.Store2(i*32+24, asuint(v.uv));
    }
})";

void skin(Geometry& mesh, const graphics::MeshDraw& draw)
{
    auto* ctx = context();
    ctx->UpdateSubresource(mesh.palette.Get(), 0, nullptr, draw.palette.data(), 0, 0);
    ID3D11ShaderResourceView* inputs[] = {mesh.rest.Get(), mesh.weights.Get(), mesh.bones.Get()};
    ctx->CSSetShader(pipeline().skin.Get(), nullptr, 0);
    ctx->CSSetShaderResources(0, 3, inputs);
    ctx->CSSetUnorderedAccessViews(0, 1, mesh.output.GetAddressOf(), nullptr);
    ctx->Dispatch(std::min(65535u, (mesh.vertexCount + 127) / 128), 1, 1);
    ID3D11ShaderResourceView* empty[3]{};
    ID3D11UnorderedAccessView* none = nullptr;
    ctx->CSSetShaderResources(0, 3, empty);
    ctx->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    ctx->CSSetShader(nullptr, nullptr, 0);
    mesh.pose = draw.pose;
}
}

GraphicsSettings& settings() { return pipeline().settings; }

void bindState(GraphicsSettings settings, bool transparent)
{
    auto& state = pipeline();
    const bool ccw = settings.frontFace == FrontFaceWinding::CounterClockwise;
    const bool wire = settings.rasterMode == RasterMode::Wireframe;
    auto& raster = state.raster[ccw + 2 * wire + 4 * settings.backfaceCulling];
    if (!raster) {
        D3D11_RASTERIZER_DESC desc{};
        desc.FillMode = wire ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
        desc.CullMode = settings.backfaceCulling ? D3D11_CULL_BACK : D3D11_CULL_NONE;
        desc.FrontCounterClockwise = ccw;
        desc.DepthClipEnable = TRUE;
        desc.MultisampleEnable = TRUE;
        check(device()->CreateRasterizerState(&desc, &raster), "create raster state");
    }
    const bool write = settings.depthWrite && !transparent;
    const bool equal = settings.depthComparison == DepthComparison::LessEqual;
    auto& depth = state.depth[write + 2 * equal + 4 * settings.depthTest];
    if (!depth) {
        D3D11_DEPTH_STENCIL_DESC desc{};
        desc.DepthEnable = settings.depthTest;
        desc.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        desc.DepthFunc = equal ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_LESS;
        check(device()->CreateDepthStencilState(&desc, &depth), "create depth state");
    }
    if (transparent && !state.blend) {
        D3D11_BLEND_DESC desc{};
        auto& rt = desc.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        rt.SrcBlendAlpha = D3D11_BLEND_ONE;
        rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        check(device()->CreateBlendState(&desc, &state.blend), "create blend state");
    }
    context()->RSSetState(raster.Get());
    context()->OMSetDepthStencilState(depth.Get(), 0);
    context()->OMSetBlendState(transparent ? state.blend.Get() : nullptr, nullptr, 0xffffffff);
}

ID3D11SamplerState* sampler(const TextureSampling& s)
{
    auto& result = pipeline().samplers[{s.wrapU, s.wrapV, s.wrapW, s.minFilter, s.magFilter, s.mipmap}];
    if (!result) {
        D3D11_SAMPLER_DESC desc{};
        desc.AddressU = address(s.wrapU);
        desc.AddressV = address(s.wrapV);
        desc.AddressW = address(s.wrapW);
        const auto filter = [](bool linear) { return linear ? D3D11_FILTER_TYPE_LINEAR : D3D11_FILTER_TYPE_POINT; };
        desc.Filter = D3D11_ENCODE_BASIC_FILTER(filter(s.minFilter == TextureFilter::Linear),
            filter(s.magFilter == TextureFilter::Linear), filter(s.mipmap == MipmapFilter::Linear),
            D3D11_FILTER_REDUCTION_TYPE_STANDARD);
        desc.MaxLOD = s.mipmap == MipmapFilter::Disabled ? 0 : D3D11_FLOAT32_MAX;
        desc.MaxAnisotropy = 1;
        desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        check(device()->CreateSamplerState(&desc, &result), "create sampler");
    }
    return result.Get();
}

void bindResource(Stage stage, UINT slot, ID3D11ShaderResourceView* view, ID3D11SamplerState* state)
{
    if (stage == Stage::Pixel) {
        context()->PSSetShaderResources(slot, 1, &view);
        context()->PSSetSamplers(slot, 1, &state);
    } else if (stage == Stage::Vertex) {
        context()->VSSetShaderResources(slot, 1, &view);
        context()->VSSetSamplers(slot, 1, &state);
    } else {
        context()->GSSetShaderResources(slot, 1, &view);
        context()->GSSetSamplers(slot, 1, &state);
    }
}

void clearResources()
{
    ID3D11ShaderResourceView* empty[16]{};
    context()->VSSetShaderResources(0, 16, empty);
    context()->PSSetShaderResources(0, 16, empty);
    context()->GSSetShaderResources(0, 16, empty);
}

ComPtr<ID3D11Buffer> buffer(UINT flags, std::size_t bytes, const void* data, UINT stride)
{
    if (!bytes || bytes > UINT_MAX) throw std::length_error("DX11 buffer size out of range");
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = UINT(bytes);
    desc.BindFlags = flags;
    if (stride) {
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride = stride;
    } else if (flags & D3D11_BIND_UNORDERED_ACCESS) {
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    }
    D3D11_SUBRESOURCE_DATA init{data};
    ComPtr<ID3D11Buffer> result;
    check(device()->CreateBuffer(&desc, data ? &init : nullptr, &result), "allocate buffer");
    return result;
}

Storage storage(UINT count, const void* data)
{
    Storage result;
    result.buffer = buffer(D3D11_BIND_UNORDERED_ACCESS, count * sizeof(float), data, sizeof(float));
    check(device()->CreateUnorderedAccessView(result.buffer.Get(), nullptr, &result.view), "create data view");
    return result;
}

void readBuffer(ID3D11Buffer* source, void* output, UINT bytes)
{
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = bytes;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    check(device()->CreateBuffer(&desc, nullptr, &staging), "create readback buffer");
    D3D11_BOX box{0, 0, 0, bytes, 1, 1};
    context()->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read data");
    std::memcpy(output, mapped.pData, bytes);
    context()->Unmap(staging.Get(), 0);
}

void drawGeometry(const graphics::MeshDraw& draw)
{
    auto& mesh = static_cast<Geometry&>(draw.geometry);
    if (!draw.palette.empty() && mesh.pose != draw.pose) skin(mesh, draw);
    UINT stride = sizeof(graphics::Vertex), offset = 0;
    auto* ctx = context();
    ctx->IASetVertexBuffers(0, 1, mesh.vertices.GetAddressOf(), &stride, &offset);
    ctx->IASetIndexBuffer(mesh.indices.Get(), DXGI_FORMAT_R32_UINT, 0);
    ctx->DrawIndexed(mesh.indexCount, 0, 0);
    ID3D11Buffer* empty = nullptr;
    ctx->IASetVertexBuffers(0, 1, &empty, &stride, &offset);
    ctx->IASetIndexBuffer(nullptr, DXGI_FORMAT_R32_UINT, 0);
}
}

namespace graphics {
bool Direct3D11::available() noexcept { return dx::device() != nullptr; }
GraphicsSettings Direct3D11::settings() { return dx::settings(); }
void Direct3D11::apply(const GraphicsSettings& value) { dx::settings() = value; }

Handle<Geometry> Direct3D11::uploadGeometry(const std::vector<Vertex>& vertices,
                                           const std::vector<unsigned>& indices,
                                           const std::vector<Influence>& influences, std::size_t joints)
{
    static_assert(sizeof(Vertex) == 32 && sizeof(Influence) == 32);
    auto mesh = std::make_unique<dx::Geometry>();
    mesh->vertexCount = UINT(vertices.size());
    mesh->indexCount = UINT(indices.size());
    const bool animated = !influences.empty();
    const UINT flags = D3D11_BIND_VERTEX_BUFFER | (animated ? D3D11_BIND_UNORDERED_ACCESS : 0);
    mesh->vertices = dx::buffer(flags, vertices.size() * sizeof(Vertex), vertices.data());
    mesh->indices = dx::buffer(D3D11_BIND_INDEX_BUFFER, indices.size() * sizeof(unsigned), indices.data());
    if (animated) {
        auto& shader = dx::pipeline().skin;
        if (!shader) shader = dx::computeShader(dx::skinSource, "GPU skinning");
        mesh->rest = dx::structured(vertices.data(), mesh->vertexCount, sizeof(Vertex));
        mesh->weights = dx::structured(influences.data(), mesh->vertexCount, sizeof(Influence));
        mesh->palette = dx::buffer(D3D11_BIND_SHADER_RESOURCE, joints * sizeof(glm::mat4), nullptr, sizeof(glm::mat4));
        dx::check(dx::device()->CreateShaderResourceView(mesh->palette.Get(), nullptr, &mesh->bones), "create palette");
        D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
        desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.Buffer.NumElements = mesh->vertexCount * 8;
        desc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        dx::check(dx::device()->CreateUnorderedAccessView(mesh->vertices.Get(), &desc, &mesh->output),
                  "create animated vertex view");
    }
    return mesh;
}

int Direct3D11::maximumImageSize(bool) { return D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION; }

Handle<Image> Direct3D11::uploadImage(int width, int height, int levels, bool cube,
                                      const std::array<const unsigned char*, 6>& faces, const std::string& label)
{
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.ArraySize = cube ? 6 : 1;
    desc.MipLevels = levels;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS | (cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0);
    dx::ComPtr<ID3D11Texture2D> texture;
    dx::check(dx::device()->CreateTexture2D(&desc, nullptr, &texture), "allocate " + label);
    for (UINT i = 0; i < desc.ArraySize; ++i)
        dx::context()->UpdateSubresource(texture.Get(), i * levels, nullptr, faces[i], width * 4, 0);
    auto result = std::make_unique<dx::Image>();
    dx::check(dx::device()->CreateShaderResourceView(texture.Get(), nullptr, &result->view), "view " + label);
    if (levels > 1) dx::context()->GenerateMips(result->view.Get());
    return result;
}

void Direct3D11::bindImage(Image& image, unsigned unit, const TextureSampling& sampling)
{
    dx::bindResource(static_cast<dx::Stage>(unit / 16), unit % 16,
                     static_cast<dx::Image&>(image).view.Get(), dx::sampler(sampling));
}

std::size_t Direct3D11::maximumLights() { return (128u << 20) / sizeof(LightRecord); }

void Direct3D11::uploadLights(Handle<LightBuffer>& buffer, const std::vector<LightRecord>& records)
{
    static_assert(sizeof(LightRecord) == 144);
    const LightRecord empty{};
    const auto count = std::max(1u, UINT(records.size()));
    const auto* data = records.empty() ? &empty : records.data();
    if (buffer) {
        auto& lights = static_cast<dx::Lights&>(*buffer);
        if (lights.count == count) {
            dx::context()->UpdateSubresource(lights.records.Get(), 0, nullptr, data, 0, 0);
            return;
        }
    }
    auto lights = std::make_unique<dx::Lights>();
    lights->count = count;
    lights->records = dx::buffer(D3D11_BIND_SHADER_RESOURCE, count * sizeof(LightRecord), data, sizeof(LightRecord));
    dx::check(dx::device()->CreateShaderResourceView(lights->records.Get(), nullptr, &lights->view),
              "create scene light view");
    buffer = std::move(lights);
}

std::vector<float> Direct3D11::dispatch(const Program& program, const std::vector<float>& data,
                                       unsigned groupsX, unsigned groupsY, unsigned groupsZ)
{
    if (!available()) throw std::logic_error("Compute dispatch requires a current Window");
    for (auto count : {groupsX, groupsY, groupsZ})
        if (!count || count > 65535) throw std::invalid_argument("DX11 group counts must be 1 through 65535");
    if (data.empty() || data.size() > (1u << 27)) throw std::length_error("Invalid compute buffer size");
    auto storage = dx::storage(UINT(data.size()), data.data());
    auto* ctx = dx::context();
    ctx->CSSetShader(static_cast<const dx::Program&>(program).compute.Get(), nullptr, 0);
    ctx->CSSetUnorderedAccessViews(1, 1, storage.view.GetAddressOf(), nullptr);
    ctx->Dispatch(groupsX, groupsY, groupsZ);
    ID3D11UnorderedAccessView* empty = nullptr;
    ctx->CSSetUnorderedAccessViews(1, 1, &empty, nullptr);
    ctx->CSSetShader(nullptr, nullptr, 0);
    std::vector<float> result(data.size());
    dx::readBuffer(storage.buffer.Get(), result.data(), UINT(data.size() * sizeof(float)));
    return result;
}
}
