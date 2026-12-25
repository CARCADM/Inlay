#include "private/sislShader.hpp"

#include "light.hpp"
#include "sisl.hpp"

#include <array>
#include <cctype>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace {

std::string uniformName(const sisl::Binding& binding)
{
    const auto& name = binding.name;
    static const std::unordered_set<std::string> materialFields{
        "baseColor", "ambientColor", "diffuseColor", "specularColor", "shininess",
        "opacity", "alphaCutoff", "metallic", "roughness", "ambientOcclusion",
        "normalScale", "packedMetalRough", "ignoreTextureAlpha", "emissiveColor", "emissiveStrength"
    };
    static const std::unordered_set<std::string> sceneFields{
        "linearOutput", "model", "viewProjection", "normalMatrix", "uvOffset", "uvScale",
        "cameraPosition", "lightDirection", "lightColor", "lightAmbientColor", "sceneAmbientColor",
        "sceneLightCount", "receiveShadows", "shadowLightIndex", "shadowViewProjection",
        "hasTexture2D", "hasCubemap", "hasNormalMap", "hasMetallicMap", "hasRoughnessMap",
        "hasOcclusionMap", "hasEmissiveMap"
    };
    static const std::unordered_set<std::string> legacyArrays{
        "sceneLightPositionType", "sceneLightDirectionRange", "sceneLightColorIntensity",
        "sceneLightSpotCosines", "shadowSettings", "shadowMatrices"
    };
    if (legacyArrays.count(name)) {
        if (!binding.extent || binding.extent > SceneLighting::legacyLightCount) {
            throw std::invalid_argument("expected a bounded legacy light array for " + name);
        }
        return name;
    }
    if (binding.extent) {
        throw std::invalid_argument("The engine expects a non-array uniform for " + name);
    }
    if (materialFields.count(name)) {
        return "material." + name;
    }
    if (!sceneFields.count(name)) {
        throw std::invalid_argument("unknown engine uniform '" + name + "'");
    }
    return name;
}

std::string textureName(const sisl::Binding& binding)
{
    const auto& name = binding.name;
    static const std::unordered_set<std::string> images{
        "surfaceTexture", "normalMap", "metallicMap", "roughnessMap", "occlusionMap",
        "emissiveMap", "directionalShadowMap"
    };
    const std::string slot = name == "albedo" ? "surfaceTexture" : name;
    std::string expected;
    if (images.count(slot)) {
        expected = "texture2D";
    } else if (slot == "surfaceCubemap") {
        expected = "textureCube";
    } else if (slot == "shadowMaps") {
        expected = "texture2DArray";
    } else {
        throw std::invalid_argument("unknown engine texture slot '" + name + "'");
    }
    if (binding.imageType != expected) {
        throw std::invalid_argument("Engine texture '" + name + "' requires " + expected);
    }
    return slot;
}

void mapStorage(const sisl::Binding& binding, SislShader& shader)
{
    // A stride alone cannot distinguish swapped members or integer fields.
    // Keep this layout in sync with LightRecord in renderer.cpp.
    static constexpr std::array<const char*, 6> fields{
        "positionType", "directionRange", "colorIntensity", "spotCosines", "shadowSettings", "shadowMatrix"
    };
    if (binding.slot != 0 || binding.name != "lights") {
        throw std::invalid_argument("Engine storage requires lights[] at binding(0), got " + binding.name);
    }
    if (binding.storageFields.size() != fields.size() || binding.stride != 144) {
        throw std::invalid_argument("lights[] requires the 144-byte SceneLight layout");
    }
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& field = binding.storageFields[i];
        const std::string type = i == fields.size() - 1 ? "mat4" : "vec4";
        if (field.name != fields[i] || field.type != type) {
            throw std::invalid_argument("lights[] field " + std::to_string(i + 1) +
                                        " must be " + type + " " + fields[i]);
        }
    }
    shader.aliases.emplace(binding.blockName.empty() ? binding.generatedName : binding.blockName, "SceneLights");
}

void mapAttributes(sisl::StageSource& stage, bool hlsl)
{
    // Standalone SiSL numbers inputs in declaration order. The engine uses a fixed mesh layout.
    static const std::unordered_map<std::string, unsigned> slots{
        {"position", 0}, {"normal", 1}, {"texCoord", 2}, {"uv", 2}
    };
    std::unordered_set<unsigned> used;
    for (const auto& binding : stage.bindings) {
        if (binding.kind != sisl::BindingKind::Attribute) {
            continue;
        }
        const auto found = slots.find(binding.name);
        const auto slot = found == slots.end() ? binding.slot : found->second;
        if (slot > 2 || !used.insert(slot).second) {
            throw std::invalid_argument("unsupported or duplicate vertex slot for " + binding.name);
        }
        if (hlsl) {
            const auto type = slot == 2 ? "float2 " : "float3 ";
            const auto prefix = type + binding.generatedName + " : TEXCOORD";
            const auto pos = stage.source.find(prefix + std::to_string(binding.slot) + ";");
            if (pos == std::string::npos)
                throw std::invalid_argument("expected " + std::string(type) + binding.name);
            stage.source.replace(pos + prefix.size(), 1, std::to_string(slot));
            continue;
        }
        const auto type = slot == 2 ? "vec2 " : "vec3 ";
        const auto layout = "layout(location = " + std::to_string(binding.slot) + ")";
        const auto pos = stage.source.find(layout + " in " + type + binding.generatedName + ";");
        if (pos == std::string::npos) {
            throw std::invalid_argument("expected " + std::string(type) + binding.name);
        }
        stage.source.replace(pos, layout.size(), "layout(location = " + std::to_string(slot) + ")");
    }
}

void adaptHlsl(sisl::Program& program, const std::string& filename)
{
    // SiSL clip coordinates use symmetric depth. Flip offscreen shadow and
    // display vertices so their textures retain Inlay's bottom-left origin.
    auto& code = program.vertex.source;
    const auto end = code.rfind("return result;");
    if (end == std::string::npos) throw std::runtime_error(filename + ": missing vertex output");
    std::string fix = "result.sislPosition.z = dot(result.sislPosition.zw, float2(0.5, 0.5));\n";
    if (filename == "Scene shadow depth shader" || filename == "Display pass" || filename == "Bloom pass")
        fix += "    result.sislPosition.y = -result.sislPosition.y;\n";
    code.insert(end, fix);

    // D3D screen-space Y increases downward. Keep the sign of SiSL dFdy,
    // particularly for tangent frames reconstructed from UV derivatives.
    auto& pixel = program.fragment.source;
    for (auto pos = pixel.find("ddy("); pos != std::string::npos; pos = pixel.find("ddy(", pos + 4)) {
        if (pos && (std::isalnum(static_cast<unsigned char>(pixel[pos - 1])) || pixel[pos - 1] == '_'))
            continue;
        pixel.insert(pos, " -");
        pos += 2;
    }

    // Each material image has independent filtering, even if SiSL uses one
    // sampler for several images. Pair sampler registers with texture slots.
    for (auto* stage : {&program.vertex, &program.fragment}) {
        auto& source = stage->source;
        for (const auto& binding : stage->bindings) {
            if (binding.kind != sisl::BindingKind::Sampler) continue;
            const auto pos = source.find("SamplerState " + binding.generatedName + " :");
            if (pos != std::string::npos) source.erase(pos, source.find(';', pos) + 1 - pos);
        }
        for (const auto& binding : stage->bindings) {
            if (binding.kind != sisl::BindingKind::Texture) continue;
            if (binding.slot >= 16) throw std::invalid_argument("DX11 material sampler limit exceeded");
            const auto sampler = "engineSampler" + std::to_string(binding.slot);
            const auto prefix = binding.generatedName + ".Sample(";
            for (auto pos = source.find(prefix); pos != std::string::npos; pos = source.find(prefix, pos)) {
                pos += prefix.size();
                source.replace(pos, source.find(',', pos) - pos, sampler);
            }
            source.insert(0, "SamplerState " + sampler + " : register(s" +
                             std::to_string(binding.slot) + ");\n");
        }
    }
}

} // namespace

SislShader compileSislShader(const std::string& filename, const std::string& vertex,
                           const std::string& fragment, bool hlsl)
{
    sisl::Program program;
    try {
        program = sisl::compile(vertex, fragment, hlsl ? sisl::Target::Hlsl : sisl::Target::Glsl430);
    } catch (const std::runtime_error& error) {
        const bool asset = filename.size() >= 5 && filename.compare(filename.size() - 5, 5, ".sisl") == 0;
        const auto stem = asset ? filename.substr(0, filename.size() - 5) : filename;
        std::string message = error.what();
        if (message.rfind("first:", 0) == 0) {
            message.replace(0, 5, stem + (asset ? ".vert.sisl" : " [vertex]"));
        } else if (message.rfind("second:", 0) == 0) {
            message.replace(0, 6, stem + (asset ? ".frag.sisl" : " [fragment]"));
        }
        throw std::runtime_error(message);
    }
    SislShader shader;
    try {
        mapAttributes(program.vertex, hlsl);
        std::unordered_set<std::string> textures;
        for (const auto* stage : {&program.vertex, &program.fragment}) {
            for (const auto& binding : stage->bindings) {
                if (binding.kind == sisl::BindingKind::Uniform) {
                    const bool output = filename == "Display pass" || filename == "Bloom pass";
                    shader.aliases.emplace(binding.generatedName, output ? binding.name : uniformName(binding));
                } else if (binding.kind == sisl::BindingKind::Storage) {
                    mapStorage(binding, shader);
                } else if (binding.kind == sisl::BindingKind::CombinedSampler ||
                           binding.kind == sisl::BindingKind::Texture) {
                    const auto slot = filename == "Display pass" && binding.name == "bloomTexture"
                        ? binding.name : textureName(binding);
                    if (!textures.insert(slot).second) {
                        throw std::invalid_argument("The engine supports one sampler per material slot: " + slot);
                    }
                    shader.aliases.emplace(binding.generatedName, slot);
                }
            }
        }
    } catch (const std::invalid_argument& error) {
        throw std::invalid_argument(filename + ": " + error.what());
    }
    if (hlsl) adaptHlsl(program, filename);
    shader.vertex = std::move(program.vertex.source);
    shader.fragment = std::move(program.fragment.source);
    return shader;
}
