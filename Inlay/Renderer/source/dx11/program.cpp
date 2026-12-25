#include "private/dx11/program.hpp"
#include "private/dx11/device.hpp"
#include "private/binaryCache.hpp"
#include "private/sislShader.hpp"
#include "light.hpp"

#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <algorithm>
#include <cstring>

namespace dx {
namespace {
using Bytes = BinaryCache::Bytes;
using Aliases = BinaryCache::Aliases;
using Stages = std::array<Bytes, 4>;

Bytes compileStage(const std::string& source, const char* target, const std::string& label)
{
    if (source.empty()) return {};
    ComPtr<ID3DBlob> binary, errors;
    const HRESULT result = D3DCompile(source.data(), source.size(), label.c_str(), nullptr, nullptr,
                                      "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &binary, &errors);
    if (FAILED(result)) {
        const auto log = errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compilation failed";
        throw std::runtime_error(label + " [" + target + "] " + log);
    }
    const auto* first = static_cast<const unsigned char*>(binary->GetBufferPointer());
    return {first, first + binary->GetBufferSize()};
}

std::string resolve(const Aliases& aliases, const std::string& name)
{
    const auto it = aliases.find(name);
    const auto& value = it == aliases.end() ? name : it->second;
    return value.rfind("material.", 0) == 0 ? value.substr(9) : value;
}

void reflect(Program& program, unsigned stage, const Bytes& code, const Aliases& aliases, bool sisl)
{
    ComPtr<ID3D11ShaderReflection> info;
    check(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&info)), "reflect shader");
    D3D11_SHADER_DESC shader{};
    check(info->GetDesc(&shader), "read shader description");
    if (stage == unsigned(Stage::Geometry) && shader.InputPrimitive != D3D_PRIMITIVE_TRIANGLE)
        throw std::invalid_argument("DX11 geometry stage must accept triangles");
    auto& constants = program.stages[stage];
    for (UINT i = 0; i < shader.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC resource{};
        check(info->GetResourceBindingDesc(i, &resource), "reflect resource");
        if (resource.Type == D3D_SIT_SAMPLER) continue;
        if (resource.Type != D3D_SIT_CBUFFER) {
            if (resource.BindPoint >= 16 || resource.BindCount != 1)
                throw std::invalid_argument("DX11 material resources require individual slots t0 through t15");
            constants.resources.emplace(resolve(aliases, resource.Name), resource.BindPoint);
            continue;
        }
        if (resource.BindPoint != 0) throw std::invalid_argument("DX11 requires draw constants at b0");
        auto* block = info->GetConstantBufferByName(resource.Name);
        D3D11_SHADER_BUFFER_DESC desc{};
        check(block->GetDesc(&desc), "reflect constant buffer");
        constants.data.resize(desc.Size);
        constants.buffer = buffer(D3D11_BIND_CONSTANT_BUFFER, desc.Size);
        for (UINT j = 0; j < desc.Variables; ++j) {
            D3D11_SHADER_VARIABLE_DESC field{};
            check(block->GetVariableByIndex(j)->GetDesc(&field), "reflect field");
            if (!(field.uFlags & D3D_SVF_USED)) continue;
            const auto name = resolve(aliases, field.Name);
            D3D11_SHADER_TYPE_DESC type{};
            check(block->GetVariableByIndex(j)->GetType()->GetDesc(&type), "reflect constant type");
            if (name == "sceneLightPositionType" || name == "sceneLightDirectionRange" ||
                name == "sceneLightColorIntensity" || name == "sceneLightSpotCosines" ||
                name == "shadowSettings" || name == "shadowMatrices") {
                const bool matrix = name == "shadowMatrices";
                if (type.Elements == 0 || type.Elements > SceneLighting::legacyLightCount ||
                    type.Type != D3D_SVT_FLOAT || type.Columns != 4 || type.Rows != (matrix ? 4 : 1))
                    throw std::invalid_argument("Incompatible DX11 light array " + name);
                const int limit = int(type.Elements);
                program.legacyLimit = program.legacyLimit ? std::min(program.legacyLimit, limit) : limit;
            }
            if (type.Class == D3D_SVC_MATRIX_ROWS)
                throw std::invalid_argument("Expected a column-major matrix for " + name);
            constants.fields.emplace(name, Constants::Field{field.StartOffset, field.Size});
        }
    }
    if (stage != 0) return;
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    for (UINT i = 0; i < shader.InputParameters; ++i) {
        D3D11_SIGNATURE_PARAMETER_DESC input{};
        check(info->GetInputParameterDesc(i, &input), "read vertex semantic");
        if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
        const std::string name = input.SemanticName;
        unsigned slot = input.SemanticIndex;
        if (name == "NORMAL") slot = 1;
        else if (name == "TEXCOORD" && !sisl) slot = 2;
        else if (name != "POSITION" && name != "TEXCOORD")
            throw std::invalid_argument("Unsupported DX11 mesh semantic " + name);
        if (slot > 2 || (!sisl && input.SemanticIndex != 0) || input.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32)
            throw std::invalid_argument("Unsupported DX11 vertex slot or type for " + name);
        const UINT offsets[] = {0, offsetof(graphics::Vertex, normal), offsetof(graphics::Vertex, uv)};
        const auto format = slot == 2 ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32G32B32_FLOAT;
        elements.push_back({input.SemanticName, input.SemanticIndex, format, 0, offsets[slot],
                            D3D11_INPUT_PER_VERTEX_DATA, 0});
    }
    if (!elements.empty())
        check(device()->CreateInputLayout(elements.data(), UINT(elements.size()), code.data(), code.size(),
                                           &program.layout), "create input layout");
}

std::unique_ptr<Program> link(const Stages& stages, const Aliases& aliases, bool sisl)
{
    auto program = std::make_unique<Program>();
    const auto& vs = stages[0];
    const auto& ps = stages[1];
    const auto& gs = stages[2];
    const auto& cs = stages[3];
    if (!cs.empty()) {
        // User compute programs have a single mutable float buffer exposed by dispatch().
        ComPtr<ID3D11ShaderReflection> info;
        check(D3DReflect(cs.data(), cs.size(), IID_PPV_ARGS(&info)), "reflect compute shader");
        D3D11_SHADER_DESC desc{};
        check(info->GetDesc(&desc), "read compute description");
        for (UINT i = 0; i < desc.BoundResources; ++i) {
            D3D11_SHADER_INPUT_BIND_DESC resource{};
            check(info->GetResourceBindingDesc(i, &resource), "reflect compute binding");
            if (resource.Type != D3D_SIT_UAV_RWSTRUCTURED || resource.BindPoint != 1 || resource.BindCount != 1)
                throw std::invalid_argument("DX11 dispatch expects RWStructuredBuffer<float> at register(u1)");
        }
        check(device()->CreateComputeShader(cs.data(), cs.size(), nullptr, &program->compute), "create compute shader");
        return program;
    }
    check(device()->CreateVertexShader(vs.data(), vs.size(), nullptr, &program->vertex), "create vertex shader");
    check(device()->CreatePixelShader(ps.data(), ps.size(), nullptr, &program->pixel), "create pixel shader");
    if (!gs.empty())
        check(device()->CreateGeometryShader(gs.data(), gs.size(), nullptr, &program->geometry), "create geometry shader");
    for (unsigned i = 0; i < 3; ++i) {
        if (!stages[i].empty()) reflect(*program, i, stages[i], aliases, sisl);
    }
    return program;
}

Bytes pack(const Stages& stages)
{
    Bytes bytes;
    for (const auto& stage : stages) {
        const auto length = static_cast<std::uint32_t>(stage.size());
        const auto start = bytes.size();
        bytes.resize(start + sizeof(length));
        std::memcpy(bytes.data() + start, &length, sizeof(length));
        bytes.insert(bytes.end(), stage.begin(), stage.end());
    }
    return bytes;
}

bool unpack(const Bytes& bytes, Stages& stages)
{
    std::size_t pos = 0;
    for (auto& stage : stages) {
        std::uint32_t size;
        if (bytes.size() - pos < sizeof(size)) return false;
        std::memcpy(&size, bytes.data() + pos, sizeof(size));
        pos += sizeof(size);
        if (size > bytes.size() - pos) return false;
        stage.assign(bytes.begin() + pos, bytes.begin() + pos + size);
        pos += size;
    }
    return pos == bytes.size();
}
}

ComPtr<ID3D11ComputeShader> computeShader(const std::string& source, const std::string& label)
{
    const auto code = compileStage(source, "cs_5_0", label);
    ComPtr<ID3D11ComputeShader> shader;
    check(device()->CreateComputeShader(code.data(), code.size(), nullptr, &shader), label);
    return shader;
}

bool Program::uses(const char* name) const
{
    for (auto& stage : stages) {
        if (stage.resources.count(name) || stage.fields.count(name)) return true;
    }
    return false;
}

void Program::write(const char* name, const void* value, std::size_t bytes) const
{
    for (auto& stage : stages) {
        const auto found = stage.fields.find(name);
        if (found == stage.fields.end()) continue;
        const auto& field = found->second;
        if (field.bytes > bytes || field.offset + field.bytes > stage.data.size())
            throw std::invalid_argument(std::string("Incompatible DX11 shader field ") + name);
        std::memcpy(stage.data.data() + field.offset, value, field.bytes);
    }
}

void Program::bind() const
{
    auto* ctx = context();
    ctx->IASetInputLayout(layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vertex.Get(), nullptr, 0);
    ctx->PSSetShader(pixel.Get(), nullptr, 0);
    ctx->GSSetShader(geometry.Get(), nullptr, 0);
    for (auto& stage : stages) {
        if (stage.buffer) ctx->UpdateSubresource(stage.buffer.Get(), 0, nullptr, stage.data.data(), 0, 0);
    }
    ctx->VSSetConstantBuffers(0, 1, stages[0].buffer.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, stages[1].buffer.GetAddressOf());
    ctx->GSSetConstantBuffers(0, 1, stages[2].buffer.GetAddressOf());
}

std::unique_ptr<Program> build(const std::string& vertex, const std::string& fragment,
                               const std::string& label, const std::string& geometry,
                               const std::string& compute, bool sisl)
{
    if (!device()) throw std::logic_error(label + ": create a Window before compiling shaders");
    for (auto* source : {&vertex, &fragment, &geometry, &compute}) {
        if (source->find('\0') != std::string::npos) throw std::invalid_argument(label + ": shader contains a null byte");
        if (!sisl && source->find("#version") != std::string::npos)
            throw std::invalid_argument(label + ": DX11 requires SiSL or HLSL. Supply a .dx11.inlay companion for GLSL.");
    }
    BinaryCache cache(label, vertex, fragment, geometry, compute, sisl, sisl ? "dx11-sisl-v3" : "dx11-sm5-v1");
    Aliases aliases;
    Bytes bytes;
    UINT format = 0;
    Stages stages;
    if (cache.restore(bytes, format, aliases) && format == 11 && unpack(bytes, stages)) {
        try {
            auto program = link(stages, aliases, sisl);
            program->cached = true;
            return program;
        } catch (const std::exception&) {
            // Retry from source when this device rejects previously compiled bytecode.
        }
    }
    const auto source = sisl ? compileSislShader(label, vertex, fragment, true) : SislShader{};
    stages[0] = compileStage(sisl ? source.vertex : vertex, "vs_5_0", label);
    stages[1] = compileStage(sisl ? source.fragment : fragment, "ps_5_0", label);
    stages[2] = compileStage(geometry, "gs_5_0", label);
    stages[3] = compileStage(compute, "cs_5_0", label);
    std::unique_ptr<Program> program;
    try {
        program = link(stages, source.aliases, sisl);
    } catch (const std::exception& error) {
        throw std::runtime_error(label + " [DX11 link] " + error.what());
    }
    if (BinaryCache::enabled()) cache.save(pack(stages), 11, source.aliases);
    return program;
}
}

namespace graphics {
Handle<Program> Direct3D11::compile(const std::string& vertex, const std::string& fragment,
                                   const std::string& label, const std::string& geometry,
                                   const std::string& compute, bool sisl)
{
    return dx::build(vertex, fragment, label, geometry, compute, sisl);
}

void Direct3D11::setCacheEnabled(bool value) { BinaryCache::setEnabled(value); }
bool Direct3D11::cacheEnabled() { return BinaryCache::enabled(); }

bool Direct3D11::loadedFromCache(const Program& program) noexcept
{
    return static_cast<const dx::Program&>(program).cached;
}

bool Direct3D11::samplesSurface(const Program& program, bool cube)
{
    return static_cast<const dx::Program&>(program).uses(cube ? "surfaceCubemap" : "surfaceTexture");
}
}
