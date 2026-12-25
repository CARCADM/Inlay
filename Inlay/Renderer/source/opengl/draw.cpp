#include "private/backend.hpp"
#include "private/opengl/device.hpp"
#include "private/opengl/geometry.hpp"
#include "private/opengl/program.hpp"
#include "private/opengl/storageBuffer.hpp"
#include "renderer.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace {
// Always fill the background without touching depth, even in wireframe mode.
class ScopedSkyboxState {
public:
    ScopedSkyboxState()
    {
        GraphicsSettings settings;
        settings.depthTest = false;
        settings.depthWrite = false;
        graphics::device().apply(settings);
        glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    }

    ~ScopedSkyboxState()
    {
        if (!seamless_) glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
        graphics::device().apply(previous_);
    }

private:
    GraphicsSettings previous_ = graphics::device().settings();
    bool seamless_ = glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS);
};

// A transparent draw must leave the caller's blending and depth-write choices intact.
class ScopedTransparency {
public:
    explicit ScopedTransparency(bool transparent) : active(transparent)
    {
        if (!active) return;
        blend = glIsEnabled(GL_BLEND);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        glGetIntegerv(GL_BLEND_SRC_RGB, &srcRGB);
        glGetIntegerv(GL_BLEND_DST_RGB, &dstRGB);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRGB);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);

        glEnable(GL_BLEND);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
    }

    ~ScopedTransparency()
    {
        if (!active) return;
        glBlendFuncSeparate(srcRGB, dstRGB, srcAlpha, dstAlpha);
        glBlendEquationSeparate(equationRGB, equationAlpha);
        glDepthMask(depthMask);
        if (!blend) glDisable(GL_BLEND);
    }

private:
    bool active;
    GLboolean blend, depthMask;
    GLint srcRGB, dstRGB, srcAlpha, dstAlpha, equationRGB, equationAlpha;
};

// Keep the selected window and caller's raster settings intact through the depth pass.
class ScopedShadowPass {
public:
    ScopedShadowPass()
        : culling_(glIsEnabled(GL_CULL_FACE)), depthTest_(glIsEnabled(GL_DEPTH_TEST)),
          scissor_(glIsEnabled(GL_SCISSOR_TEST))
    {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer_);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer_);
        glGetIntegerv(GL_VIEWPORT, viewport_);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_);
        glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &texture_);
        glGetIntegerv(GL_POLYGON_MODE, polygonMode_);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc_);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask_);
        glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth_);
        glGetDoublev(GL_DEPTH_RANGE, depthRange_);
    }

    ~ScopedShadowPass()
    {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFramebuffer_);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer_);
        glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
        glUseProgram(program_);
        glBindVertexArray(vao_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, texture_);
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode_[0]);
        glDepthFunc(depthFunc_);
        glDepthMask(depthMask_);
        glClearDepth(clearDepth_);
        glDepthRange(depthRange_[0], depthRange_[1]);
        if (culling_) glEnable(GL_CULL_FACE);
        if (!depthTest_) glDisable(GL_DEPTH_TEST);
        if (scissor_) glEnable(GL_SCISSOR_TEST);
    }

private:
    GLint drawFramebuffer_, readFramebuffer_, viewport_[4], program_, vao_, texture_, polygonMode_[2], depthFunc_;
    GLboolean culling_, depthTest_, scissor_, depthMask_;
    GLdouble clearDepth_, depthRange_[2];
};

} // namespace

// A draw can sample the same image on several units. Restore each binding on scope exit.
class ScopedTextureBindings {
public:
    ScopedTextureBindings() = default;
    ScopedTextureBindings(const ScopedTextureBindings&) = delete;
    ScopedTextureBindings& operator=(const ScopedTextureBindings&) = delete;

    void bind(GLuint unit, const TextureBinding& slot, bool cube = false)
    {
        if (!count_) glGetIntegerv(GL_ACTIVE_TEXTURE, &previousUnit_);
        auto& saved = units_.at(count_);
        ++count_;
        saved.unit = unit;
        saved.target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        glActiveTexture(GL_TEXTURE0 + unit);
        glGetIntegerv(cube ? GL_TEXTURE_BINDING_CUBE_MAP : GL_TEXTURE_BINDING_2D, &saved.image);
        glGetIntegeri_v(GL_SAMPLER_BINDING, unit, &saved.sampler);
        if (slot.image.valid()) slot.image.bind(unit, slot.sampling);
        else glBindTexture(saved.target, 0);
    }

    ~ScopedTextureBindings()
    {
        if (!count_) return;
        while (count_) {
            const auto& saved = units_[--count_];
            glActiveTexture(GL_TEXTURE0 + saved.unit);
            glBindTexture(saved.target, saved.image);
            glBindSampler(saved.unit, saved.sampler);
        }
        glActiveTexture(previousUnit_);
    }

private:
    struct Unit {
        GLuint unit;
        GLenum target;
        GLint image;
        GLint sampler;
    };
    std::array<Unit, 7> units_;
    std::size_t count_ = 0;
    GLint previousUnit_ = GL_TEXTURE0;
};

namespace graphics {
struct GlShadowMap final : ShadowMap {
    GLuint framebuffer = 0;
    GLuint texture = 0;
    int resolution = 0;
    GLuint legacyTexture = 0;
    int legacyLayer = -1;

    ~GlShadowMap() override
    {
        if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
        if (texture) glDeleteTextures(1, &texture);
        if (legacyTexture) glDeleteTextures(1, &legacyTexture);
    }

    // Older custom shaders expect a standalone sampler2D. Only copy a layer when
    // one of those shaders actually requests it, once per changed depth image.
    void bindDirectionalLayer(int layer)
    {
        if (!legacyTexture) glGenTextures(1, &legacyTexture);
        glBindTexture(GL_TEXTURE_2D, legacyTexture);
        if (legacyLayer == layer) return;
        GLint previous = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, texture, 0, layer);
        glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 0, 0, resolution, resolution, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, previous);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        constexpr GLfloat border[] = {1, 1, 1, 1};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
        legacyLayer = layer;
    }
};


int OpenGL::maximumShadowLayers()
{
    GLint limit = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &limit);
    return limit;
}

Handle<ShadowMap> OpenGL::createShadowMap(int resolution, int layers)
{
    auto next = std::make_unique<GlShadowMap>();
    next->resolution = resolution;
    ScopedShadowPass restore;
    glGenFramebuffers(1, &next->framebuffer);
    glGenTextures(1, &next->texture);
    if (!next->framebuffer || !next->texture)
        throw std::runtime_error("Could not allocate scene shadow objects");
    glBindTexture(GL_TEXTURE_2D_ARRAY, next->texture);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT24, resolution, resolution, layers,
                 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, next->framebuffer);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, next->texture, 0, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Cannot allocate shadow layers. Reduce resolution or shadow light count");
    return next;
}

struct GlShadowPass final : ShadowPass {
    ScopedShadowPass restore;
    GlShadowMap& map;
    const GlProgram& shader;
    GLint cutoffLocation, modelLocation, viewLocation;

    GlShadowPass(GlShadowMap& map, const GlProgram& shader)
        : map(map), shader(shader), cutoffLocation(shader.location("material.alphaCutoff")),
          modelLocation(shader.location("model")), viewLocation(shader.location("viewProjection"))
    {
    }
};


Handle<ShadowPass> OpenGL::beginShadows(ShadowMap& target, const Program& program)
{
    auto& map = static_cast<GlShadowMap&>(target);
    const auto& shader = static_cast<const GlProgram&>(program);
    auto pass = std::make_unique<GlShadowPass>(map, shader);
    glBindFramebuffer(GL_FRAMEBUFFER, map.framebuffer);
    glViewport(0, 0, map.resolution, map.resolution);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDepthRange(0.0, 1.0);
    glClearDepth(1.0);
    glUseProgram(shader.program);
    glUniform1i(shader.location("surfaceTexture"), 0);
    glUniform1i(shader.location("surfaceCubemap"), 1);
    return pass;
}

void OpenGL::beginLayer(ShadowPass& target, int layer, const glm::mat4& matrix)
{
    auto& pass = static_cast<GlShadowPass&>(target);
    if (layer == pass.map.legacyLayer) pass.map.legacyLayer = -1;
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, pass.map.texture, 0, layer);
    glClear(GL_DEPTH_BUFFER_BIT);
    glUniformMatrix4fv(pass.viewLocation, 1, GL_FALSE, glm::value_ptr(matrix));
}

void OpenGL::drawCaster(const ShadowPass& target, const MeshDraw& draw, const Material& material,
                const glm::mat4& model, const UVRegion& region)
{
    const auto& pass = static_cast<const GlShadowPass&>(target);
    const auto& shader = pass.shader;
    glUniformMatrix4fv(pass.modelLocation, 1, GL_FALSE, glm::value_ptr(model));
    ScopedTextureBindings images;
    glUniform1f(pass.cutoffLocation, material.alphaCutoff);
    if (material.alphaCutoff > 0) {
        glUniform1f(shader.location("material.opacity"), material.opacity);
        glUniform1i(shader.location("hasTexture2D"), material.texture2D.image.valid());
        glUniform1i(shader.location("hasCubemap"), material.cubemap.image.valid());
        if (material.texture2D.image.valid()) images.bind(0, material.texture2D);
        if (material.cubemap.image.valid()) images.bind(1, material.cubemap, true);
        glUniform2f(shader.location("uvOffset"), region.offset.x, region.offset.y);
        glUniform2f(shader.location("uvScale"), region.scale.x, region.scale.y);
    }
    drawGeometry(draw);
}

void GlProgram::uploadUniforms(const SurfaceDraw& surface) const
{
    const auto& uv = surface.uv;
    const auto model = surface.transform.matrix();
    const GLint normalLocation = location("normalMatrix");
    glm::mat3 normalMatrix(1.0f);
    if (normalLocation >= 0) {
        // Transform has rotation and scale but no shear. Its inverse transpose
        // is R * inverse(S). A determinant threshold rejects valid small meshes.
        const auto scale = surface.transform.scale.toGlm();
        for (int axis = 0; axis < 3; ++axis) {
            if (!scale[axis] || !std::isfinite(1.0f / scale[axis]))
                throw std::invalid_argument("Lit mesh scale must have a finite inverse");
            const auto rotation = glm::vec3(model[axis]) / scale[axis];
            normalMatrix[axis] = rotation / scale[axis];
        }
    }

    // OpenGL ignores location -1, so shaders may omit any unused inputs.
    glUseProgram(program);
    glUniform1i(location("linearOutput"), windowPresentation::linearColor());
    glUniformMatrix4fv(location("model"), 1, GL_FALSE, glm::value_ptr(model));
    glUniformMatrix4fv(location("viewProjection"), 1, GL_FALSE, glm::value_ptr(surface.viewProjection));
    glUniformMatrix3fv(normalLocation, 1, GL_FALSE, glm::value_ptr(normalMatrix));
    glUniform2f(location("uvOffset"), uv.offset.x, uv.offset.y);
    glUniform2f(location("uvScale"), uv.scale.x, uv.scale.y);

    const auto setVector = [&](const char* name, const glm::vec3& value) {
        glUniform3fv(location(name), 1, glm::value_ptr(value));
    };
    setVector("material.baseColor", surface.material.baseColor);
    setVector("material.ambientColor", surface.material.ambientColor);
    setVector("material.diffuseColor", surface.material.diffuseColor);
    setVector("material.specularColor", surface.material.specularColor);
    glUniform1f(location("material.shininess"), surface.material.shininess);
    glUniform1f(location("material.opacity"), surface.material.opacity);

    glUniform1f(location("material.alphaCutoff"), surface.material.alphaCutoff);
    setVector("material.emissiveColor", surface.material.emissiveColor);
    glUniform1f(location("material.emissiveStrength"), surface.material.emissiveStrength);
    glUniform1f(location("material.normalScale"), surface.material.normalScale);
    glUniform1i(location("material.packedMetalRough"), surface.material.packedMetalRough);
    glUniform1i(location("material.ignoreTextureAlpha"), surface.material.ignoreTextureAlpha);
    glUniform1f(location("material.metallic"), surface.material.metallic);
    glUniform1f(location("material.roughness"), surface.material.roughness);
    glUniform1f(location("material.ambientOcclusion"), surface.material.ambientOcclusion);

    setVector("cameraPosition", surface.cameraPosition);
    setVector("lightDirection", surface.lighting.direction);
    setVector("lightColor", surface.lighting.color);
    setVector("lightAmbientColor", surface.lighting.ambientColor);
}

// Mirrors SceneLight in the std430 block.
static_assert(sizeof(LightRecord) == 144 && offsetof(LightRecord, shadowMatrix) == 80);

struct GlLightBuffer final : LightBuffer {
    StorageBuffer storage;
};


std::size_t OpenGL::maximumLights()
{
    GLint64 bytes = 0;
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &bytes);
    return static_cast<std::size_t>(bytes) / sizeof(LightRecord);
}

void OpenGL::uploadLights(Handle<LightBuffer>& buffer, const std::vector<LightRecord>& records)
{
    // Keep a valid binding even when the scene has no lights.
    if (!buffer) buffer = std::make_unique<GlLightBuffer>();
    auto& storage = static_cast<GlLightBuffer&>(*buffer).storage;
    const LightRecord empty{};
    if (records.empty()) storage.upload(&empty, sizeof(empty));
    else storage.upload(records.data(), records.size() * sizeof(LightRecord));
}

namespace {
void uploadSceneLighting(const GlProgram& shader, const SceneLights* scene, const glm::vec3& fallback)
{
    glUniform3fv(shader.location("sceneAmbientColor"), 1,
                 glm::value_ptr(scene ? scene->ambient : fallback));
    GLint count = scene ? static_cast<GLint>(scene->records.size()) : -1;
    // GLSL 330 assets may still declare bounded light arrays.
    if (shader.legacyLimit && count > 0) {
        count = std::min(count, shader.legacyLimit);
        const auto& records = scene->records;
        std::array<glm::vec4, SceneLighting::legacyLightCount> values;
        constexpr glm::vec4 LightRecord::*fields[] = {&LightRecord::positionType, &LightRecord::directionRange,
                                                      &LightRecord::colorIntensity, &LightRecord::spotCosines};
        for (std::size_t i = 0; i < shader.sceneLightArrays.size(); ++i) {
            const GLint location = shader.sceneLightArrays[i];
            if (location < 0) continue;
            for (int j = 0; j < count; ++j) values[j] = records[j].*fields[i];
            glUniform4fv(location, count, glm::value_ptr(values.front()));
        }
    }
    glUniform1i(shader.location("sceneLightCount"), count);
}

}

void OpenGL::drawSurface(const MeshDraw& draw, const SurfaceDraw& inputs, const Program& program,
                 const SceneLights* scene, ShadowMap* shadows)
{
    const auto& state = static_cast<const GlProgram&>(program);
    auto* map = static_cast<GlShadowMap*>(shadows);
    std::optional<ScopedSkyboxState> skybox;
    if (inputs.skybox) skybox.emplace();
    const auto& material = inputs.material;
    const auto& surface = material.texture2D;
    const auto& cube = material.cubemap;
    ScopedStorageBinding lightBinding(0, scene && state.sceneBuffer ? static_cast<const GlLightBuffer&>(scene->buffer).storage.name() : 0);
    state.uploadUniforms(inputs);
    uploadSceneLighting(state, scene, inputs.lighting.ambientColor);

    // Different sampler types must use distinct units, even when one image is absent.
    const GLint textureLocation = state.location("surfaceTexture");
    const GLint cubeLocation = state.location("surfaceCubemap");
    const GLint shadowLocation = state.location("directionalShadowMap");
    const GLint layersLocation = state.location("shadowMaps");
    const GLint settingsLocation = state.location("shadowSettings[0]");
    const GLint matricesLocation = state.location("shadowMatrices[0]");
    GLint shadowIndex = -1;
    int legacyLayer = -1;
    const bool receives = map != nullptr;
    const bool useLayers = receives && layersLocation >= 0;
    glUniform1i(state.location("receiveShadows"), receives);
    if (scene && scene->records.size() && (shadowLocation >= 0 || settingsLocation >= 0 || matricesLocation >= 0)) {
        const auto& records = scene->records;
        const auto limit = state.legacyLimit ? state.legacyLimit : static_cast<int>(SceneLighting::legacyLightCount);
        const int count = std::min(static_cast<int>(records.size()), limit);
        std::array<glm::vec4, SceneLighting::legacyLightCount> settings;
        std::array<glm::mat4, SceneLighting::legacyLightCount> matrices;
        for (int i = 0; i < count; ++i) {
            settings[i] = receives ? records[i].shadowSettings : glm::vec4(0);
            matrices[i] = records[i].shadowMatrix;
            if (shadowLocation >= 0 && shadowIndex < 0 && settings[i].x > 0 &&
                records[i].positionType.w == static_cast<float>(LightType::Directional)) {
                shadowIndex = i;
                legacyLayer = static_cast<int>(settings[i].x) - 1;
                glUniformMatrix4fv(state.location("shadowViewProjection"), 1, GL_FALSE, glm::value_ptr(matrices[i]));
            }
        }
        glUniform4fv(settingsLocation, count, glm::value_ptr(settings.front()));
        glUniformMatrix4fv(matricesLocation, count, GL_FALSE, glm::value_ptr(matrices.front()));
    }
    glUniform1i(state.location("shadowLightIndex"), shadowIndex);
    glUniform1i(layersLocation, 3);
    glUniform1i(textureLocation, 0);
    glUniform1i(cubeLocation, 1);
    glUniform1i(shadowLocation, 2);
    // A custom shader may read only the presence flags, with no active sampler.
    glUniform1i(state.location("hasTexture2D"), surface.image.valid());
    glUniform1i(state.location("hasCubemap"), cube.image.valid());

    GLint previousUnit = GL_TEXTURE0, previousShadow = 0;
    GLint previousLayers = 0;
    if (shadowIndex >= 0 || useLayers) glGetIntegerv(GL_ACTIVE_TEXTURE, &previousUnit);
    ScopedTextureBindings images;
    const auto bindMap = [&](GLuint unit, const TextureBinding& slot, const char* name, const char* presence) {
        const GLint location = state.location(name);
        glUniform1i(location, unit);
        glUniform1i(state.location(presence), slot.image.valid());
        if (location >= 0 && slot.image.valid()) images.bind(unit, slot);
    };
    bindMap(4, material.normalMap, "normalMap", "hasNormalMap");
    bindMap(5, material.metallicMap, "metallicMap", "hasMetallicMap");
    bindMap(6, material.roughnessMap, "roughnessMap", "hasRoughnessMap");
    bindMap(7, material.occlusionMap, "occlusionMap", "hasOcclusionMap");
    bindMap(8, material.emissiveMap, "emissiveMap", "hasEmissiveMap");
    if (textureLocation >= 0) images.bind(0, surface);
    if (cubeLocation >= 0) images.bind(1, cube, true);
    if (shadowIndex >= 0) {
        glActiveTexture(GL_TEXTURE2);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousShadow);
        map->bindDirectionalLayer(legacyLayer);
    }
    if (useLayers) {
        glActiveTexture(GL_TEXTURE3);
        glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &previousLayers);
        glBindTexture(GL_TEXTURE_2D_ARRAY, map->texture);
    }

    // Every mesh uses the same winding and culling rules from Core.
    ScopedTransparency blending(inputs.transparent);
    drawGeometry(draw);
    glBindVertexArray(0);

    if (shadowIndex >= 0) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousShadow));
    }
    if (useLayers) {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D_ARRAY, static_cast<GLuint>(previousLayers));
    }
    if (shadowIndex >= 0 || useLayers) glActiveTexture(previousUnit);
}

} // namespace graphics
