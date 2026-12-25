#include "private/opengl/program.hpp"
#include "private/opengl/device.hpp"
#include "private/opengl/shaderCache.hpp"
#include "private/sislShader.hpp"
#include "private/opengl/storageBuffer.hpp"
#include "light.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <unordered_map>

namespace {
std::string shaderLog(GLuint object, bool program)
{
    GLint length = 0;
    if (program) glGetProgramiv(object, GL_INFO_LOG_LENGTH, &length);
    else glGetShaderiv(object, GL_INFO_LOG_LENGTH, &length);
    std::string log(std::max(length, 1), '\0');
    if (program) glGetProgramInfoLog(object, length, nullptr, log.data());
    else glGetShaderInfoLog(object, length, nullptr, log.data());
    return log;
}
GLuint compileStage(GLenum type, const std::string& source, const std::string& label)
{
    GLuint shader = glCreateShader(type);
    if (!shader) throw std::runtime_error(label + ": could not allocate shader stage");
    const char* data = source.c_str();
    glShaderSource(shader, 1, &data, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        auto log = shaderLog(shader, false);
        glDeleteShader(shader);
        throw std::runtime_error(label + " compilation failed: " + log);
    }
    return shader;
}

constexpr std::array<const char*, 4> sceneLightArrayNames{
    "sceneLightPositionType", "sceneLightDirectionRange", "sceneLightColorIntensity", "sceneLightSpotCosines"
};

// Only check active engine uniforms. Custom shaders can omit fields they don't use.
void validateUniforms(GLuint program, const std::string& label,
                      std::array<GLint, sceneLightArrayNames.size()>& sceneLightArrays,
                      GLint& legacyLimit, const std::unordered_map<std::string, std::string>& aliases)
{
    static const std::unordered_map<std::string, GLenum> expected = {
        {"linearOutput", GL_BOOL},
        {"model", GL_FLOAT_MAT4}, {"viewProjection", GL_FLOAT_MAT4}, {"normalMatrix", GL_FLOAT_MAT3},
        {"cameraPosition", GL_FLOAT_VEC3}, {"lightDirection", GL_FLOAT_VEC3},
        {"lightColor", GL_FLOAT_VEC3}, {"lightAmbientColor", GL_FLOAT_VEC3},
        {"sceneLightCount", GL_INT}, {"sceneAmbientColor", GL_FLOAT_VEC3},
        {"material.baseColor", GL_FLOAT_VEC3}, {"material.ambientColor", GL_FLOAT_VEC3},
        {"material.diffuseColor", GL_FLOAT_VEC3}, {"material.specularColor", GL_FLOAT_VEC3},
        {"material.shininess", GL_FLOAT}, {"material.opacity", GL_FLOAT},
        {"material.alphaCutoff", GL_FLOAT},
        {"material.metallic", GL_FLOAT}, {"material.roughness", GL_FLOAT},
        {"material.ambientOcclusion", GL_FLOAT}, {"material.normalScale", GL_FLOAT},
        {"material.emissiveColor", GL_FLOAT_VEC3}, {"material.emissiveStrength", GL_FLOAT},
        {"normalMap", GL_SAMPLER_2D}, {"metallicMap", GL_SAMPLER_2D},
        {"roughnessMap", GL_SAMPLER_2D}, {"occlusionMap", GL_SAMPLER_2D},
        {"emissiveMap", GL_SAMPLER_2D}, {"hasNormalMap", GL_BOOL},
        {"hasMetallicMap", GL_BOOL}, {"hasRoughnessMap", GL_BOOL},
        {"hasOcclusionMap", GL_BOOL}, {"hasEmissiveMap", GL_BOOL}, {"receiveShadows", GL_BOOL},
        {"uvOffset", GL_FLOAT_VEC2}, {"uvScale", GL_FLOAT_VEC2},
        {"surfaceTexture", GL_SAMPLER_2D}, {"surfaceCubemap", GL_SAMPLER_CUBE},
        {"hasTexture2D", GL_BOOL}, {"hasCubemap", GL_BOOL},
        {"shadowLightIndex", GL_INT}, {"shadowViewProjection", GL_FLOAT_MAT4},
        {"directionalShadowMap", GL_SAMPLER_2D}, {"shadowMaps", GL_SAMPLER_2D_ARRAY}
    };

    GLint count = 0, maxLength = 0;
    glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
    glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &maxLength);
    std::string name(std::max(1, maxLength), '\0');
    for (GLint i = 0; i < count; ++i) {
        GLsizei length = 0;
        GLint size = 0;
        GLenum type = 0;
        glGetActiveUniform(program, i, maxLength, &length, &size, &type, name.data());
        const std::string activeName(name.data(), length);
        const bool isArray = activeName.size() >= 3 && activeName.compare(activeName.size() - 3, 3, "[0]") == 0;
        auto key = isArray ? activeName.substr(0, activeName.size() - 3) : activeName;
        const auto alias = aliases.find(key);
        if (alias != aliases.end()) {
            key = alias->second;
        }
        const auto array = std::find(sceneLightArrayNames.begin(), sceneLightArrayNames.end(), key);
        if (array != sceneLightArrayNames.end()) {
            if (!isArray || type != GL_FLOAT_VEC4 || size > static_cast<GLint>(SceneLighting::legacyLightCount))
                throw std::runtime_error(label + ": incompatible scene light array '" + key + "'");
            legacyLimit = legacyLimit ? std::min(legacyLimit, size) : size;
            sceneLightArrays[array - sceneLightArrayNames.begin()] = glGetUniformLocation(program, name.data());
            continue;
        }
        if (key == "shadowMatrices" || key == "shadowSettings") {
            legacyLimit = legacyLimit ? std::min(legacyLimit, size) : size;
            const GLenum expectedType = key == "shadowMatrices" ? GL_FLOAT_MAT4 : GL_FLOAT_VEC4;
            if (!isArray || type != expectedType || size > static_cast<GLint>(SceneLighting::legacyLightCount))
                throw std::runtime_error(label + ": incompatible shadow array '" + key + "'");
            continue;
        }
        auto it = expected.find(key);
        if (it != expected.end() && (type != it->second || size != 1 || isArray))
            throw std::runtime_error(label + ": incompatible engine uniform '" + key + "'");
    }
}

}

graphics::GlProgram::~GlProgram()
{
    if (!program) return;
    // A shadow pass or compute dispatch may later save and restore the active program.
    GLint current = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &current);
    if (static_cast<GLuint>(current) == program) glUseProgram(0);
    glDeleteProgram(program);
}

GLint graphics::GlProgram::location(const std::string& name) const
{
    const auto found = locations.find(name);
    if (found != locations.end()) return found->second;
    return locations.emplace(name, glGetUniformLocation(program, name.c_str())).first->second;
}

bool graphics::OpenGL::samplesSurface(const Program& program, bool cube)
{
    return static_cast<const GlProgram&>(program).location(cube ? "surfaceCubemap" : "surfaceTexture") >= 0;
}

bool graphics::OpenGL::loadedFromCache(const Program& program) noexcept
{
    return static_cast<const GlProgram&>(program).fromCache;
}

std::vector<float> graphics::OpenGL::dispatch(const Program& program, const std::vector<float>& data,
                                      unsigned groupsX, unsigned groupsY, unsigned groupsZ)
{
    if (!glGetString(GL_VERSION)) throw std::logic_error("Shader dispatch requires a current Window");
    const unsigned groups[] = {groupsX, groupsY, groupsZ};
    for (GLuint axis = 0; axis < 3; ++axis) {
        GLint limit = 0;
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, axis, &limit);
        if (!groups[axis] || groups[axis] > static_cast<unsigned>(limit))
            throw std::invalid_argument("Compute group counts must be positive and within GPU limits");
    }

    StorageBuffer buffer;
    const auto bytes = data.size() * sizeof(float);
    buffer.upload(data.data(), bytes);
    std::vector<float> result(data.size());
    ScopedStorageBinding binding(1, buffer.name());
    GLint previous = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
    glUseProgram(static_cast<const graphics::GlProgram&>(program).program);
    glDispatchCompute(groupsX, groupsY, groupsZ);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, static_cast<GLsizeiptr>(bytes), result.data());
    glUseProgram(glIsProgram(previous) ? previous : 0);
    return result;
}

graphics::Handle<graphics::Program> graphics::OpenGL::compile(
    const std::string& vertex, const std::string& fragment, const std::string& label,
    const std::string& geometry, const std::string& compute, bool sislSource)
{
    if (!glad_glCreateShader || !glGetString(GL_VERSION))
        throw std::runtime_error(label + ": create a Window before compiling shaders");
    // The native driver takes null-terminated source. Reject truncation before
    // checking the cache so the parsed program always matches the asset.
    for (const auto* source : {&vertex, &fragment, &geometry, &compute}) {
        if (source->find('\0') != std::string::npos)
            throw std::invalid_argument(label + ": shader source contains a null byte");
    }
    auto state = std::make_unique<GlProgram>();
    state->program = glCreateProgram();
    if (!state->program) throw std::runtime_error(label + ": could not allocate program");

    ShaderCache cache(label, vertex, fragment, geometry, compute, sislSource);
    SislShader translated;
    auto& aliases = translated.aliases;
    state->fromCache = cache.restore(state->program, aliases);
    if (!state->fromCache) {
        if (sislSource) {
            translated = compileSislShader(label, vertex, fragment);
        }
        // Mark each attached stage for deletion immediately so a later failure also releases it.
        const auto attach = [&](GLenum type, const std::string& source, const char* stage) {
            if (source.empty()) return;
            GLuint id = compileStage(type, source, label + " [" + stage + "]");
            glAttachShader(state->program, id);
            glDeleteShader(id);
        };
        attach(GL_VERTEX_SHADER, sislSource ? translated.vertex : vertex, "vertex");
        attach(GL_GEOMETRY_SHADER, geometry, "geometry");
        attach(GL_FRAGMENT_SHADER, sislSource ? translated.fragment : fragment, "fragment");
        attach(GL_COMPUTE_SHADER, compute, "compute");
        glLinkProgram(state->program);
        GLint ok = 0;
        glGetProgramiv(state->program, GL_LINK_STATUS, &ok);
        if (!ok) throw std::runtime_error(label + " linking failed: " + shaderLog(state->program, true));
        GLuint stages[3];
        GLsizei count = 0;
        glGetAttachedShaders(state->program, 3, &count, stages);
        for (GLsizei i = 0; i < count; ++i) glDetachShader(state->program, stages[i]);
    }

    if (!geometry.empty()) {
        GLint input = 0;
        glGetProgramiv(state->program, GL_GEOMETRY_INPUT_TYPE, &input);
        if (input != GL_TRIANGLES)
            throw std::runtime_error(label + ": geometry stage must accept triangles");
    }
    if (compute.empty()) {
        validateUniforms(state->program, label, state->sceneLightArrays, state->legacyLimit, aliases);
        // SiSL reflects the block separately from the storage array. Cache its
        // alias with the uniforms so binary hits follow the same binding path.
        std::string lightBlock = "SceneLights";
        for (const auto& [generated, engine] : aliases) {
            if (engine == "SceneLights") {
                lightBlock = generated;
                continue;
            }
            const auto location = glGetUniformLocation(state->program, generated.c_str());
            state->locations.emplace(engine, location);
            if (engine == "shadowMatrices" || engine == "shadowSettings") {
                state->locations.emplace(engine + "[0]", location);
            }
        }
        auto block = glGetProgramResourceIndex(state->program, GL_SHADER_STORAGE_BLOCK,
                                                     lightBlock.c_str());
        if (!sislSource && block == GL_INVALID_INDEX) {
            block = glGetProgramResourceIndex(state->program, GL_SHADER_STORAGE_BLOCK, LEGACY_LIGHT_BLOCK);
        }
        state->sceneBuffer = block != GL_INVALID_INDEX;
        if (state->sceneBuffer) glShaderStorageBlockBinding(state->program, block, 0);
    }
    if (!state->fromCache) {
        cache.save(state->program, aliases);
    }
    return state;
}
