#include "renderer.hpp"
#include "core.hpp"
#include "private/occlusion.hpp"
#include "private/shaderState.hpp"
#include "private/storageBuffer.hpp"
#include "util.hpp"
#include "windowpresentation.hpp"
#include <glad/gl.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <limits>
#include <list>
#include <stdexcept>
#include <string>
#include <utility>
#include <unordered_map>
#include <cstring>
#include <algorithm>
#include <array>

namespace {
Viewer* activeViewer = nullptr;
Skybox skySettings;
std::unique_ptr<Renderer> skyMesh;
std::uint64_t nextGeometryId = 1;

// Mirrors SceneLight in the std430 block. Each member starts on a 16-byte boundary.
struct alignas(16) LightRecord {
    glm::vec4 positionType;
    glm::vec4 directionRange;
    glm::vec4 colorIntensity;
    glm::vec4 spotCosines;
    glm::vec4 shadowSettings{0};
    glm::mat4 shadowMatrix{1};
};
static_assert(sizeof(LightRecord) == 144 && offsetof(LightRecord, shadowMatrix) == 80);

struct LightBuffer {
    StorageBuffer gpu;
    std::vector<LightRecord> records;
    std::vector<LightRecord> pending;
};

struct DrawBuffer {
    std::unordered_map<const SceneLighting*, LightBuffer> lightBuffers;
    std::vector<const Renderer*> meshes;
    std::size_t removed = 0;
    const SceneLighting* scene = nullptr;
    std::unordered_map<const SceneLighting*, SceneShadows> shadowMaps;
};

DrawBuffer& drawBuffer()
{
    static DrawBuffer buffer;
    return buffer;
}

struct Vertex { glm::vec3 position; glm::vec3 normal; Vector2 uv; };

const Vector2* checkedTexCoords(const std::vector<Vector2>& coords, std::size_t count)
{
    if (!coords.empty() && coords.size() != count)
        throw std::invalid_argument("Texture coordinates must be empty or match the point count");
    return coords.empty() ? nullptr : coords.data();
}

const glm::vec3* checkedNormals(const std::vector<glm::vec3>& normals, std::size_t count)
{
    if (!normals.empty() && normals.size() != count)
        throw std::invalid_argument("Normals must be empty or match the point count");
    return normals.empty() ? nullptr : normals.data();
}

void positive(float value)
{
    if (!std::isfinite(value) || value <= 0.0f)
        throw std::invalid_argument("Primitive dimensions must be finite and positive");
}

// Duplicate face vertices so primitive normals remain flat at hard edges.
const std::vector<Vector2> quadUV{{0,0}, {1,0}, {1,1}, {0,1}};

struct Mesh {
    std::vector<glm::vec3> points, normals;
    std::vector<unsigned int> indices;
    std::vector<Vector2> texCoords;
    // Supply corners counterclockwise as seen from outside. Indices and normals share that order.
    void face(const std::vector<glm::vec3>& corners, const std::vector<Vector2>& uv)
    {
        const auto base = static_cast<unsigned int>(points.size());
        const auto normal = glm::normalize(glm::cross(corners[1] - corners[0], corners[2] - corners[0]));
        for (const auto& point : corners) {
            points.push_back(point);
            normals.push_back(normal);
        }
        texCoords.insert(texCoords.end(), uv.begin(), uv.end());
        for (unsigned int i = 1; i + 1 < corners.size(); ++i)
            indices.insert(indices.end(), {base, base + i, base + i + 1});
    }
    Renderer renderer(RenderType type = RenderType::ThreeD) const { return Renderer(points, indices, normals, type, texCoords); }
};
}

// The heap allocation keeps the LRU entry stable when a Renderer moves into a scene.
struct Renderer::Geometry {
    struct Buffers {
        GLuint vao = 0, vbo = 0, ebo = 0;

        ~Buffers()
        {
            if (vao) glDeleteVertexArrays(1, &vao);
            if (ebo) glDeleteBuffers(1, &ebo);
            if (vbo) glDeleteBuffers(1, &vbo);
        }
    };

    struct Pool {
        std::uint64_t budget = 0;
        std::uint64_t used = 0;
        std::list<Geometry*> resident;
    };

    static Pool& pool()
    {
        static Pool state;
        return state;
    }

    static void shutdown() noexcept
    {
        auto& state = pool();
        while (!state.resident.empty()) state.resident.front()->release();
        state.budget = 0;
    }

    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;
    glm::vec3 halfExtent{0};
    bool frustumCulling = true;
    static constexpr std::size_t unregistered = std::numeric_limits<std::size_t>::max();
    std::size_t drawIndex = unregistered;

    // Leave holes on removal. Pack survivors in registration order before a draw
    // or when holes fill half the registry, so churn without rendering stays bounded.
    static void compact(DrawBuffer& buffer) noexcept
    {
        if (!buffer.removed) return;
        std::size_t next = 0;
        for (const auto* mesh : buffer.meshes) {
            if (!mesh) continue;
            mesh->geometry_->drawIndex = next;
            buffer.meshes[next++] = mesh;
        }
        buffer.meshes.resize(next);
        buffer.removed = 0;
    }

    std::unique_ptr<Buffers> buffers;
    std::list<Geometry*>::iterator position;

    ~Geometry() { release(); }

    std::uint64_t bytes() const noexcept
    {
        return vertices.size() * sizeof(Vertex) + indices.size() * sizeof(unsigned int);
    }

    bool release() noexcept
    {
        if (!buffers) return false;
        auto& state = pool();
        state.resident.erase(position);
        state.used -= bytes();
        buffers.reset();
        return true;
    }

    void ensureResident()
    {
        auto& state = pool();
        if (buffers) {
            state.resident.splice(state.resident.end(), state.resident, position);
            return;
        }
        if (!glad_glGenBuffers || !glGetString(GL_VERSION))
            throw std::logic_error("Create a Window before loading geometry");
        if (state.budget && bytes() > state.budget - state.used) {
            throw std::runtime_error("Geometry budget exceeded: need " + std::to_string(bytes()) +
                " bytes, available " + std::to_string(state.budget - state.used) +
                ". Unload meshes or raise the geometry budget.");
        }

        auto pending = std::make_unique<Buffers>();
        glGenVertexArrays(1, &pending->vao);
        glGenBuffers(1, &pending->vbo);
        glGenBuffers(1, &pending->ebo);
        if (!pending->vao || !pending->vbo || !pending->ebo)
            throw std::runtime_error("Could not allocate mesh buffers");

        GLint previousArray = 0, previousBuffer = 0;
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousArray);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousBuffer);
        glBindVertexArray(pending->vao);
        glBindBuffer(GL_ARRAY_BUFFER, pending->vbo);
        const auto vertexBytes = vertices.size() * sizeof(Vertex);
        glBufferData(GL_ARRAY_BUFFER, vertexBytes, vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, pending->ebo);
        const auto indexBytes = indices.size() * sizeof(unsigned int);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indexBytes, indices.data(), GL_STATIC_DRAW);

        GLint uploadedVertices = 0, uploadedIndices = 0;
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &uploadedVertices);
        glGetBufferParameteriv(GL_ELEMENT_ARRAY_BUFFER, GL_BUFFER_SIZE, &uploadedIndices);
        const auto attribute = [](GLuint slot, GLint components, std::size_t offset) {
            glVertexAttribPointer(slot, components, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                  reinterpret_cast<void*>(offset));
            glEnableVertexAttribArray(slot);
        };
        attribute(0, 3, offsetof(Vertex, position));
        attribute(1, 3, offsetof(Vertex, normal));
        attribute(2, 2, offsetof(Vertex, uv));
        glBindVertexArray(previousArray);
        glBindBuffer(GL_ARRAY_BUFFER, previousBuffer);
        if (uploadedVertices != static_cast<GLint>(vertexBytes) || uploadedIndices != static_cast<GLint>(indexBytes))
            throw std::runtime_error("Could not upload mesh vertices and indices");

        position = state.resident.insert(state.resident.end(), this);
        buffers = std::move(pending);
        state.used += bytes();
        windowPresentation::setGeometryCleanup(shutdown);
    }

    void draw() const
    {
        glBindVertexArray(buffers->vao);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indices.size()), GL_UNSIGNED_INT, nullptr);
    }
};

void GPUResourceManager::setGeometryBudget(std::uint64_t bytes)
{
    if (!glad_glGetString || !glGetString(GL_VERSION))
        throw std::logic_error("Create a Window before setting the geometry budget");
    auto& state = Renderer::Geometry::pool();
    if (bytes && bytes < state.used)
        throw std::invalid_argument("Geometry budget below current usage. Unload meshes or call trimGeometryTo first.");
    state.budget = bytes;
    windowPresentation::setGeometryCleanup(Renderer::Geometry::shutdown);
}

std::uint64_t GPUResourceManager::geometryBudget() noexcept { return Renderer::Geometry::pool().budget; }
std::uint64_t GPUResourceManager::geometryUsage() noexcept { return Renderer::Geometry::pool().used; }
std::uint64_t GPUResourceManager::geometryCount() noexcept { return Renderer::Geometry::pool().resident.size(); }

std::uint64_t GPUResourceManager::sizeBytes(const Renderer& mesh) noexcept
{
    return mesh.geometry_ ? mesh.geometry_->bytes() : 0;
}

bool GPUResourceManager::isResident(const Renderer& mesh) noexcept
{
    return mesh.geometry_ && mesh.geometry_->buffers;
}

void GPUResourceManager::load(const Renderer& mesh)
{
    if (!mesh.geometry_) throw std::logic_error("Cannot load a moved-from Renderer");
    mesh.geometry_->ensureResident();
}

bool GPUResourceManager::unload(const Renderer& mesh) noexcept
{
    return mesh.geometry_ && mesh.geometry_->release();
}

std::uint64_t GPUResourceManager::trimGeometryTo(std::uint64_t bytes)
{
    auto& state = Renderer::Geometry::pool();
    const auto initial = state.used;
    while (state.used > bytes) state.resident.front()->release();
    return initial - state.used;
}

namespace {
int cellSize(int pixels, int count, int padding, int spacing)
{
    if (count <= 0 || padding < 0 || spacing < 0)
        throw std::invalid_argument("Sprite grid needs positive counts and nonnegative padding and spacing");
    const auto available = pixels - 2LL * padding - (count - 1LL) * spacing;
    if (available < count || available % count != 0)
        throw std::invalid_argument("Sprite grid must divide the image into equal, whole-pixel frames");
    return static_cast<int>(available / count);
}
}

SpriteSheet::SpriteSheet(const Texture& image, SpriteGrid grid, float fps) : grid_(grid)
{
    if (!image.valid() || image.isCubemap())
        throw std::invalid_argument("Sprite sheets require a 2D texture");
    cellSize(image.width(), grid.columns, grid.paddingX, grid.spacingX);
    cellSize(image.height(), grid.rows, grid.paddingY, grid.spacingY);
    if (grid.rows > std::numeric_limits<int>::max() / grid.columns)
        throw std::invalid_argument("Too many sprite frames");
    count_ = grid.columns * grid.rows;
    setFrameRate(fps);
}

int SpriteSheet::frame() const
{
    if (!count_) throw std::logic_error("Configure a sprite sheet first");
    if (fps_ == 0) return index_;
    const double ticks = std::floor((Engine::elapsedSeconds() - start_) * fps_);
    return static_cast<int>(std::fmod(index_ + std::fmod(ticks, count_), count_));
}

void SpriteSheet::setFrame(int index)
{
    if (index < 0 || index >= count_) throw std::out_of_range("Sprite frame outside configured grid");
    index_ = index;
    start_ = Engine::elapsedSeconds();
}

void SpriteSheet::step()
{
    setFrame((frame() + 1) % count_);
}

void SpriteSheet::backstep()
{
    const int current = frame();
    setFrame(current ? current - 1 : count_ - 1);
}

void SpriteSheet::setFrameRate(float fps)
{
    if (!std::isfinite(fps) || fps < 0) throw std::invalid_argument("Sprite FPS must be finite and nonnegative");
    if (fps == fps_ && count_) return;
    setFrame(frame());
    fps_ = fps;
}

UVRegion SpriteSheet::region(const Texture& image, const UVRegion& local) const
{
    if (!count_) return local;
    if (!image.valid() || image.isCubemap()) throw std::invalid_argument("Sprite sheets require a 2D texture");
    const int width = cellSize(image.width(), grid_.columns, grid_.paddingX, grid_.spacingX);
    const int height = cellSize(image.height(), grid_.rows, grid_.paddingY, grid_.spacingY);
    const int current = frame();
    const int column = current % grid_.columns;
    // Image rows start at the top, while texture coordinates start at the bottom.
    const int row = grid_.rows - 1 - current / grid_.columns;
    const float x = static_cast<float>(grid_.paddingX + column * (width + 1LL * grid_.spacingX));
    const float y = static_cast<float>(grid_.paddingY + row * (height + 1LL * grid_.spacingY));
    const float u = static_cast<float>(width) / image.width();
    const float v = static_cast<float>(height) / image.height();
    return {{x / image.width() + local.offset.x * u, y / image.height() + local.offset.y * v},
            {local.scale.x * u, local.scale.y * v}};
}

void Material::setSpriteSheet(const Texture& image, SpriteGrid grid, float fps)
{
    spriteSheet = SpriteSheet(image, grid, fps);
    texture2D.image = image;
    texture2D.sampling.minFilter = TextureFilter::Nearest;
    texture2D.sampling.magFilter = TextureFilter::Nearest;
    texture2D.sampling.mipmap = MipmapFilter::Disabled;
}

void Renderer::resetMaterial()
{
    Material replacement;
    replacement.shader = type_ == RenderType::TwoD ? ShaderCompiler::builtin2D() : ShaderCompiler::builtin3D();
    material = std::move(replacement);
}

Renderer::Renderer(const std::vector<glm::vec3>& points,
                   const std::vector<unsigned int>& indices,
                   const std::vector<glm::vec3>& normals, RenderType type,
                   const std::vector<Vector2>& texCoords)
    : Renderer(points.data(), points.size(), indices.data(), indices.size(),
        checkedNormals(normals, points.size()), type, checkedTexCoords(texCoords, points.size()))
{}

Renderer::Renderer(const glm::vec3* points, std::size_t pointCount,
                   const unsigned int* indices, std::size_t indexCount,
                   const glm::vec3* normals, RenderType type, const Vector2* texCoords)
    : type_(type)
{
    if (type != RenderType::TwoD && type != RenderType::ThreeD)
        throw std::invalid_argument("Unknown mesh render type");
    if (!points || !indices || pointCount == 0 || indexCount == 0 || indexCount % 3 != 0)
        throw std::invalid_argument("Mesh requires points and triangle index triples");
    if (pointCount > static_cast<std::size_t>(std::numeric_limits<int>::max()) / sizeof(Vertex) ||
        indexCount > static_cast<std::size_t>(std::numeric_limits<int>::max()) / sizeof(unsigned int))
        throw std::invalid_argument("Mesh exceeds supported buffer size");

    // Initialize the registry before any mesh that may unregister during static teardown.
    (void)drawBuffer();
    std::vector<Vertex> vertices(pointCount);
    glm::vec3 low = points[0], high = points[0];
    for (std::size_t i = 0; i < pointCount; ++i) {
        for (int axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(points[i][axis]) || (normals && !std::isfinite(normals[i][axis])))
                throw std::invalid_argument("Mesh coordinates and normals must be finite");
        }
        const Vector2 uv = texCoords ? texCoords[i] : Vector2{};
        if (!std::isfinite(uv.x) || !std::isfinite(uv.y))
            throw std::invalid_argument("Texture coordinates must be finite");
        vertices[i] = {points[i], normals ? normals[i] : glm::vec3(0.0f), uv};
        low = glm::min(low, points[i]);
        high = glm::max(high, points[i]);
    }
    for (std::size_t i = 0; i < indexCount; i += 3) {
        const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
        if (a >= pointCount || b >= pointCount || c >= pointCount)
            throw std::invalid_argument("Mesh index is out of range");
        if (!normals) {
            const auto normal = glm::cross(points[b] - points[a], points[c] - points[a]);
            vertices[a].normal += normal;
            vertices[b].normal += normal;
            vertices[c].normal += normal;
        }
    }
    if (!normals) {
        for (auto& vertex : vertices) {
            const float length = glm::length(vertex.normal);
            vertex.normal = length > 0.0f ? vertex.normal / length : glm::vec3(0, 0, 1);
        }
    }

    if (!texCoords) {
        const glm::vec3 extent = high - low;
        std::array<int, 3> axes{0, 1, 2};
        if (type == RenderType::ThreeD) {
            std::stable_sort(axes.begin(), axes.end(), [&](int a, int b) {
                return extent[a] > extent[b];
            });
            if (axes[0] > axes[1]) std::swap(axes[0], axes[1]);
        }
        auto coordinate = [&](const glm::vec3& point, int axis) {
            if (!std::isfinite(extent[axis]))
                return (point[axis] * 0.5f - low[axis] * 0.5f) /
                       (high[axis] * 0.5f - low[axis] * 0.5f);
            return extent[axis] > 0.0f ? (point[axis] - low[axis]) / extent[axis] : 0.5f;
        };
        for (auto& vertex : vertices)
            vertex.uv = {coordinate(vertex.position, axes[0]), coordinate(vertex.position, axes[1])};
    }

    localCenter_ = low * 0.5f + high * 0.5f;
    resetMaterial();
    geometry_ = std::make_unique<Geometry>();
    geometry_->halfExtent = glm::max(high - localCenter_, localCenter_ - low);
    geometry_->vertices = std::move(vertices);
    geometry_->indices.assign(indices, indices + indexCount);
    geometry_->ensureResident();
    geometryId_ = nextGeometryId++;
}

SceneLighting::SceneLighting()
{
    // The registry must outlive any scene that may detach during static teardown.
    (void)drawBuffer();
}

SceneLighting::~SceneLighting()
{
    auto& buffer = drawBuffer();
    if (buffer.scene == this) buffer.scene = nullptr;
    buffer.shadowMaps.erase(this);
    buffer.lightBuffers.erase(this);
}

void SceneLighting::activate() const noexcept
{
    Renderer::setDrawBufferScene(this);
}

void Renderer::setDrawBufferScene(const SceneLighting* scene) noexcept
{
    drawBuffer().scene = scene;
}

namespace {
// Project the local box onto each OpenGL clip plane. Keeping the test homogeneous
// handles boxes crossing the eye plane and avoids perspective division.
bool intersectsFrustum(const glm::mat4& clipFromLocal, const glm::vec3& center, const glm::vec3& halfExtent)
{
    const auto rows = glm::transpose(clipFromLocal);
    const auto clipCenter = clipFromLocal * glm::vec4(center, 1.0f);
    for (int axis = 0; axis < 3; ++axis) {
        const float scale = std::abs(clipCenter.w) + std::abs(clipCenter[axis]);
        const float tolerance = 8.0f * std::numeric_limits<float>::epsilon() * std::max(1.0f, scale);
        for (float sign : {-1.0f, 1.0f}) {
            const auto normal = glm::vec3(rows[3] + sign * rows[axis]);
            const float radius = glm::dot(glm::abs(normal), halfExtent);
            const float distance = clipCenter.w + sign * clipCenter[axis];
            if (distance + radius < -tolerance) return false;
        }
    }
    return true;
}
}

void Renderer::setFrustumCulling(bool enabled)
{
    if (!geometry_) throw std::logic_error("Cannot configure a moved-from Renderer");
    geometry_->frustumCulling = enabled;
}

bool Renderer::visibleIn(const glm::mat4& viewProjection) const
{
    if (!geometry_) throw std::logic_error("Cannot draw a moved-from Renderer");
    return !geometry_->frustumCulling ||
           intersectsFrustum(viewProjection * transform.matrix(), localCenter_, geometry_->halfExtent);
}

bool Renderer::usesBlending(bool refresh) const
{
    if (material.alphaCutoff > 0) return false;
    if (material.opacity < 1) return true;
    const auto& shader = material.shader.state_;
    return ((!shader || shader->location("surfaceTexture") >= 0) && material.texture2D.image.hasTransparency(refresh)) ||
           ((!shader || shader->location("surfaceCubemap") >= 0) && material.cubemap.image.hasTransparency(refresh));
}

bool Renderer::castsShadow() const
{
    if (type_ != RenderType::ThreeD || !material.castShadows) return false;
    if (material.alphaCutoff > 0) return material.opacity >= material.alphaCutoff;
    // Opaque depth draws need only the last known alpha classification, never the color maps.
    return material.opacity >= 1.0f && !material.texture2D.image.hasTransparency(false) &&
           !material.cubemap.image.hasTransparency(false);
}

void Renderer::drawRegistered()
{
    auto& buffer = drawBuffer();
    Geometry::compact(buffer);
    const auto* scene = buffer.scene;
    const auto view = activeViewer ? activeViewer->viewMatrix() : glm::mat4(1);
    const auto projection = activeViewer ? activeViewer->projection : glm::mat4(1);
    const auto camera = activeViewer ? activeViewer->transform.position.toGlm() : glm::vec3(0, 0, 5);
    const auto viewProjection = projection * view;

    // Sort only 3D submissions. The registry also determines stable tie order and shadow cache identity.
    auto* hierarchy = HiZ::current();
    const bool frontToBack = hierarchy && Core::graphicsSettings().depthWrite;
    struct Submission {
        const Renderer* mesh;
        float depth;
    };
    std::vector<const Renderer*> ordered;
    std::vector<Submission> opaque, blended;
    std::vector<const Renderer*> visible;
    visible.reserve(buffer.meshes.size());
    ordered.reserve(buffer.meshes.size());
    bool needsShadows = false;
    for (const auto* mesh : buffer.meshes) {
        if (!mesh->visibleIn(viewProjection)) continue;
        visible.push_back(mesh);
        if (mesh->type_ == RenderType::TwoD) continue;
        needsShadows |= mesh->material.receiveShadows;
        // Sorting must not restore unloaded surface images before visibility is known.
        if (!mesh->usesBlending(!hierarchy)) {
            if (frontToBack) {
                const auto bounds = hierarchy->project(viewProjection * mesh->transform.matrix(),
                                                       mesh->localCenter_, mesh->geometry_->halfExtent);
                opaque.push_back({mesh, bounds.nearest});
            } else {
                ordered.push_back(mesh);
            }
            continue;
        }
        const auto center = view * mesh->transform.matrix() * glm::vec4(mesh->localCenter_, 1);
        // Identity projection maps increasing Z to increasing depth. Perspective looks down -Z.
        const float depth = projection[2][2] > 0 ? center.z : -center.z;
        if (!std::isfinite(depth)) throw std::invalid_argument("Transparent mesh depth must be finite");
        blended.push_back({mesh, depth});
    }
    std::stable_sort(opaque.begin(), opaque.end(), [](const Submission& a, const Submission& b) {
        return a.depth < b.depth;
    });
    for (const auto& entry : opaque) ordered.push_back(entry.mesh);
    std::stable_sort(blended.begin(), blended.end(), [](const Submission& a, const Submission& b) {
        return a.depth > b.depth;
    });
    for (const auto& entry : blended) ordered.push_back(entry.mesh);

    const SceneShadows* shadows = nullptr;
    if (scene && needsShadows) {
        // An off-camera caster can still project onto a visible receiver.
        auto& map = buffer.shadowMaps.try_emplace(scene).first->second;
        map.prepare(*scene, buffer.meshes);
        shadows = &map;
    }
    if (scene && !ordered.empty()) prepareSceneLights(*scene, shadows);
    auto next = ordered.begin();
    for (const auto* mesh : visible) {
        if (mesh->type_ == RenderType::TwoD) mesh->drawWithLighting(nullptr, viewProjection, camera, nullptr, true);
        else (*next++)->drawWithLighting(scene, viewProjection, camera, shadows, true);
    }
}

bool Renderer::RegisterRenderable(const Renderer& renderable)
{
    if (!renderable.geometry_) throw std::logic_error("Cannot register a moved-from Renderer");
    auto& meshes = drawBuffer().meshes;
    if (renderable.geometry_->drawIndex != Geometry::unregistered) return false;
    meshes.push_back(&renderable);
    renderable.geometry_->drawIndex = meshes.size() - 1;
    if (meshes.size() == 1) windowPresentation::setBeforeSwap(drawRegistered);
    return true;
}

bool Renderer::RemoveRenderable(const Renderer& renderable) noexcept
{
    if (!renderable.geometry_ || renderable.geometry_->drawIndex == Geometry::unregistered) return false;
    auto& buffer = drawBuffer();
    buffer.meshes[renderable.geometry_->drawIndex] = nullptr;
    renderable.geometry_->drawIndex = Geometry::unregistered;
    ++buffer.removed;
    if (buffer.removed * 2 >= buffer.meshes.size()) Geometry::compact(buffer);
    if (buffer.meshes.empty()) {
        buffer.shadowMaps.clear();
        buffer.lightBuffers.clear();
        windowPresentation::setBeforeSwap(nullptr);
    }
    return true;
}

void Renderer::PurgeDrawBuffer() noexcept
{
    auto& buffer = drawBuffer();
    if (buffer.meshes.empty()) return;
    for (const auto* mesh : buffer.meshes) {
        if (mesh) mesh->geometry_->drawIndex = Geometry::unregistered;
    }
    buffer.meshes.clear();
    buffer.removed = 0;
    buffer.shadowMaps.clear();
    buffer.lightBuffers.clear();
    windowPresentation::setBeforeSwap(nullptr);
}

Renderer::~Renderer()
{
    RemoveRenderable(*this);
}

Renderer::Renderer(Renderer&& other) noexcept { *this = std::move(other); }

Renderer& Renderer::operator=(Renderer&& other) noexcept
{
    if (this != &other) {
        RemoveRenderable(*this);
        RemoveRenderable(other);
        geometry_ = std::move(other.geometry_);
        transform = other.transform;
        uvRegion = other.uvRegion;
        material = std::move(other.material);
        lighting = other.lighting;
        type_ = other.type_;
        localCenter_ = other.localCenter_;
        geometryId_ = std::exchange(other.geometryId_, 0);
    }
    return *this;
}

Viewer::Viewer()
{
    if (!activeViewer) activate();
}

Viewer::~Viewer() { deactivate(); }

void Viewer::activate() noexcept { activeViewer = this; }

void Viewer::deactivate() noexcept
{
    if (activeViewer == this) activeViewer = nullptr;
}

Viewer* Viewer::active() noexcept { return activeViewer; }

glm::mat4 Viewer::viewMatrix() const
{
    const glm::vec3 position = transform.position.toGlm();
    const glm::vec3 scale = transform.scale.toGlm();
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(position[axis]) || !std::isfinite(scale[axis]) || scale[axis] == 0.0f)
            throw std::invalid_argument("Viewer transform must be finite with nonzero scale");
    }
    // A camera moves the world in the opposite direction of its world transform.
    const glm::mat4 view = glm::inverse(transform.matrix());
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            if (!std::isfinite(view[column][row]))
                throw std::invalid_argument("Viewer transform cannot be inverted reliably");
    return view;
}

glm::mat4 Viewer::viewProjectionMatrix() const
{
    return projection * viewMatrix();
}

void Renderer::draw() const
{
    draw(activeViewer ? activeViewer->viewProjectionMatrix() : glm::mat4(1.0f),
         activeViewer ? activeViewer->transform.position.toGlm() : glm::vec3(0, 0, 5));
}

void Renderer::draw(const SceneLighting& scene) const
{
    draw(scene, activeViewer ? activeViewer->viewProjectionMatrix() : glm::mat4(1.0f),
         activeViewer ? activeViewer->transform.position.toGlm() : glm::vec3(0, 0, 5));
}

namespace {
bool validColor(const glm::vec3& color)
{
    return std::isfinite(color.x) && std::isfinite(color.y) && std::isfinite(color.z)
        && color.x >= 0 && color.y >= 0 && color.z >= 0;
}

// Always fill the background without touching depth, even in wireframe mode.
class ScopedSkyboxState {
public:
    ScopedSkyboxState()
    {
        GraphicsSettings settings;
        settings.depthTest = false;
        settings.depthWrite = false;
        Core::setGraphicsSettings(settings);
        glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    }

    ~ScopedSkyboxState()
    {
        if (!seamless_) glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
        Core::setGraphicsSettings(previous_);
    }

private:
    GraphicsSettings previous_ = Core::graphicsSettings();
    bool seamless_ = glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS);
};

void drawSkybox()
{
    if (!skySettings.enabled || !activeViewer || activeViewer->projection[3][3] != 0.0f) return;

    // Keep the perspective rays but drop camera translation, scale and both clip distances.
    Transform orientation;
    orientation.rotation = activeViewer->transform.rotation;
    auto projection = activeViewer->projection;
    for (int column = 0; column < 4; ++column) projection[column][2] = 0.0f;
    const ScopedSkyboxState state;
    skyMesh->draw(projection * glm::transpose(orientation.matrix()), glm::vec3(0));
}
}

void Renderer::setSkybox(const Skybox& sky)
{
    if (!sky.cubemap.isCubemap())
        throw std::invalid_argument("Skybox requires a cubemap loaded with Texture::loadCubemap");
    if (!validColor(sky.tint) || !std::isfinite(sky.intensity) || sky.intensity < 0 ||
        !validColor(sky.tint * sky.intensity) || !std::isfinite(sky.yaw))
        throw std::invalid_argument("Skybox requires finite yaw and finite nonnegative tint and intensity");

    const auto rotation = Math::fromEulerDegrees({0, sky.yaw, 0});
    if (!skyMesh) {
        auto mesh = std::make_unique<Renderer>(Renderer::cube());
        mesh->setFrustumCulling(false);
        mesh->material.shader = ShaderCompiler::builtin2D();
        skyMesh = std::move(mesh);
    }
    skySettings = sky;
    skyMesh->material.cubemap.image = sky.cubemap;
    skyMesh->material.baseColor = sky.tint * sky.intensity;
    skyMesh->transform.rotation = rotation;
    windowPresentation::setBackground(drawSkybox, clearSkybox);
}

Skybox Renderer::skybox()
{
    return skySettings;
}

void Renderer::clearSkybox() noexcept
{
    windowPresentation::setBackground(nullptr, nullptr);
    skyMesh.reset();
    skySettings = {};
}

namespace {
void validateSurface(const Material& material, const Lighting& lighting, const UVRegion& region)
{
    if (!validColor(material.baseColor) || !validColor(material.ambientColor) ||
        !validColor(material.diffuseColor) || !validColor(material.specularColor) ||
        !std::isfinite(material.shininess) || material.shininess < 1 ||
        !std::isfinite(material.opacity) || material.opacity < 0 || material.opacity > 1)
        throw std::invalid_argument("Material colors must be finite/nonnegative, shininess >= 1, opacity in [0,1]");

    if (material.shader.isCompute())
        throw std::invalid_argument("A material requires a graphics shader, not a compute shader");
    const auto fraction = [](float value) { return value >= 0 && value <= 1; };
    if (!fraction(material.alphaCutoff))
        throw std::invalid_argument("Material alphaCutoff must be in [0,1]");
    if (!fraction(material.metallic) || !fraction(material.roughness) || !fraction(material.ambientOcclusion))
        throw std::invalid_argument("Metallic, roughness and ambient occlusion must be in [0,1]");
    if (!validColor(material.emissiveColor) || !std::isfinite(material.emissiveStrength) ||
        material.emissiveStrength < 0 || !std::isfinite(material.normalScale) || material.normalScale < 0)
        throw std::invalid_argument("Emission and normal scale must be finite and nonnegative");

    const float directionLength = glm::length(lighting.direction);
    if (!validColor(lighting.color) || !validColor(lighting.ambientColor) ||
        !std::isfinite(directionLength) || directionLength == 0)
        throw std::invalid_argument("Lighting needs finite colors and a finite nonzero direction");

    if (!std::isfinite(region.offset.x) || !std::isfinite(region.offset.y) ||
        !std::isfinite(region.scale.x) || !std::isfinite(region.scale.y))
        throw std::invalid_argument("UV region offset and scale must be finite");
}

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

glm::mat4 directionalShadowProjection(const DirectionalShadowBounds& bounds, const glm::vec3& direction)
{
    const auto minimum = bounds.minimum.toGlm();
    const auto maximum = bounds.maximum.toGlm();
    const auto finite = [](const glm::vec3& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    const auto extent = maximum - minimum;
    const float radius = glm::length(extent * 0.5f);
    if (!finite(minimum) || !finite(maximum) || !std::isfinite(radius) ||
        glm::any(glm::lessThanEqual(extent, glm::vec3(0.0f))))
        throw std::invalid_argument("Shadow bounds need finite minimum and maximum with positive extents");
    const auto center = minimum + extent * 0.5f;
    const glm::vec3 up = std::abs(direction.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const float padding = std::max(0.01f, radius * 0.01f);
    const auto view = glm::lookAt(center - direction * (radius + 2.0f * padding), center, up);
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(std::numeric_limits<float>::lowest());
    for (const float x : {minimum.x, maximum.x}) {
        for (const float y : {minimum.y, maximum.y}) {
            for (const float z : {minimum.z, maximum.z}) {
                const auto corner = glm::vec3(view * glm::vec4(x, y, z, 1));
                if (!finite(corner)) throw std::invalid_argument("Shadow bounds exceed supported precision");
                low = glm::min(low, corner);
                high = glm::max(high, corner);
            }
        }
    }
    return glm::ortho(low.x - padding, high.x + padding, low.y - padding, high.y + padding,
                      -high.z - padding, -low.z + padding) * view;
}

// Only projection inputs belong in this snapshot. Brightness, filtering and bias
// affect shading, so editing them should never force a new depth pass.
struct ShadowView {
    SceneLighting::LightId id;
    LightType type;
    glm::vec3 position{0};
    glm::vec3 direction{0};
    float range = 0;
    float outer = 0;
    int firstLayer = 0;
    bool sixFaces = false;
    glm::mat4 projection{1};

    bool matches(const Light& light) const
    {
        if (type != light.type) return false;
        if (type != LightType::Directional &&
            (position != light.transform.position.toGlm() || range != light.range)) return false;
        if (type == LightType::Spot && outer != light.outerAngleDegrees) return false;
        return type == LightType::Point ||
               direction == Math::rotate({0, 0, -1}, light.transform.rotation).toGlm();
    }

    glm::mat4 faceMatrix(int face) const
    {
        if (!sixFaces) return projection;
        static const glm::vec3 axes[] = {
            {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
        };
        const auto axis = axes[face];
        const glm::vec3 up = axis.y == 0 ? glm::vec3(0, -1, 0) : glm::vec3(0, 0, axis.y);
        return projection * glm::lookAt(glm::vec3(0), axis, up) * glm::translate(glm::mat4(1), -position);
    }
};

bool shadowsEnabled(const Light& light)
{
    if (!(light.shadowStrength >= 0 && light.shadowStrength <= 1) ||
        !(light.shadowBias >= 0 && light.shadowBias <= 1) ||
        light.shadowFilterRadius < 0 || light.shadowFilterRadius > 2)
        throw std::invalid_argument("Shadow strength and bias must be in [0,1] and filter radius in [0,2]");
    return light.castShadows && light.receiveShadows && light.shadowStrength > 0 && light.intensity > 0;
}

ShadowView makeShadowView(SceneLighting::LightId id, const Light& light, int layer,
                          const DirectionalShadowBounds& bounds, int resolution)
{
    ShadowView view{id, light.type};
    view.firstLayer = layer;
    if (light.type != LightType::Point)
        view.direction = Math::rotate({0, 0, -1}, light.transform.rotation).toGlm();
    if (light.type == LightType::Directional) {
        view.projection = directionalShadowProjection(bounds, view.direction);
        return view;
    }
    view.position = light.transform.position.toGlm();
    view.range = light.range;
    if (!std::isfinite(view.position.x) || !std::isfinite(view.position.y) ||
        !std::isfinite(view.position.z) || !std::isfinite(view.range) || view.range <= 0)
        throw std::invalid_argument("Local shadows need a finite light position and positive range");
    if (light.type == LightType::Spot) {
        view.outer = light.outerAngleDegrees;
        if (!(view.outer > 0 && view.outer <= 90))
            throw std::invalid_argument("Spot shadow outer angle must be in (0,90]");
    } else if (light.type != LightType::Point) {
        throw std::invalid_argument("Unknown shadow light type");
    }

    // Near-hemispherical cones cannot be represented reliably by a single perspective view.
    view.sixFaces = light.type == LightType::Point || view.outer >= 85.0f;
    const float nearPlane = view.range * 0.001f;
    if (view.sixFaces) {
        // Overlap neighboring faces by the largest filter radius plus a texel for rounding.
        const float halfWidth = nearPlane * (1.0f + 6.0f / resolution);
        view.projection = glm::frustum(-halfWidth, halfWidth, -halfWidth, halfWidth, nearPlane, view.range);
    } else {
        const glm::vec3 up = std::abs(view.direction.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
        view.projection = glm::perspective(glm::radians(2 * view.outer), 1.0f, nearPlane, view.range) *
                          glm::lookAt(glm::vec3(0), view.direction, up) *
                          glm::translate(glm::mat4(1), -view.position);
    }
    return view;
}
}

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

struct DirectionalShadowMap::State {
    // Cached depth must not keep a removed caster's image alive.
    struct MaskSlot {
        std::weak_ptr<Texture::State> image;
        TextureSampling sampling;
        std::uint64_t revision = 0;

        bool operator==(const MaskSlot& other) const noexcept
        {
            const auto& x = sampling;
            const auto& y = other.sampling;
            return revision == other.revision && !image.owner_before(other.image) && !other.image.owner_before(image) &&
                   x.wrapU == y.wrapU && x.wrapV == y.wrapV && x.wrapW == y.wrapW &&
                   x.minFilter == y.minFilter && x.magFilter == y.magFilter && x.mipmap == y.mipmap;
        }

        void bind(ScopedTextureBindings& images, GLuint unit, GLint presence, bool cube) const
        {
            auto texture = image.lock();
            glUniform1i(presence, texture != nullptr);
            if (texture) images.bind(unit, {Texture(std::move(texture)), sampling}, cube);
        }
    };

    struct Caster {
        std::uint64_t geometryId;
        glm::mat4 model;
        float cutoff = 0;
        float opacity = 1;
        UVRegion uv;
        MaskSlot surface, cube;

        bool operator==(const Caster& other) const noexcept
        {
            return geometryId == other.geometryId && model == other.model &&
                   cutoff == other.cutoff && opacity == other.opacity &&
                   uv.offset.x == other.uv.offset.x && uv.offset.y == other.uv.offset.y &&
                   uv.scale.x == other.uv.scale.x && uv.scale.y == other.uv.scale.y &&
                   surface == other.surface && cube == other.cube;
        }
    };

    Shader depthShader;
    GLuint framebuffer = 0;
    GLuint texture = 0;
    int resolution = 0;
    const SceneLighting* scene = nullptr;
    int layers = 0;
    std::vector<ShadowView> views;
    std::vector<Caster> casters;
    GLuint legacyTexture = 0;
    int legacyLayer = -1;

    ~State()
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

DirectionalShadowMap::DirectionalShadowMap() = default;
DirectionalShadowMap::~DirectionalShadowMap() = default;

void DirectionalShadowMap::prepare(const SceneLighting& scene, const std::vector<const Renderer*>& casters)
{
    prepareLights(scene, casters, scene.shadowBounds, scene.shadowResolution, 0);
}

void DirectionalShadowMap::prepare(const SceneLighting& scene, SceneLighting::LightId lightId,
                                   const DirectionalShadowBounds& bounds,
                                   const std::vector<const Renderer*>& casters, int resolution)
{
    if (scene.light(lightId).type != LightType::Directional)
        throw std::invalid_argument("Directional shadows require a directional light");
    prepareLights(scene, casters, bounds, resolution, lightId);
}

void DirectionalShadowMap::prepareLights(const SceneLighting& scene, const std::vector<const Renderer*>& casters,
                                         const DirectionalShadowBounds& bounds, int resolution,
                                         SceneLighting::LightId selected)
{
    if (scene.shadowLayerBudget < 0) throw std::invalid_argument("Shadow layer budget must be nonnegative");
    const bool hasDepth = state_ && state_->scene;
    if (state_) state_->scene = nullptr;

    // Filter lights first. A scene with shadows disabled still validates borrowed
    // mesh pointers, but needs no caster matrices, mask snapshots or GPU queries.
    std::vector<const SceneLighting::Entry*> candidates;
    if (scene.shadowLayerBudget > 0 && !casters.empty()) {
        for (const auto& entry : scene.lights_) {
            if ((!selected || entry.id == selected) && shadowsEnabled(entry.light))
                candidates.push_back(&entry);
        }
    }
    if (candidates.empty()) {
        for (const auto* caster : casters) {
            if (!caster || !caster->geometry_) throw std::invalid_argument("Shadow casters must be live meshes");
        }
        state_.reset();
        return;
    }
    // Keep pointers local to preparation. The cached snapshot stores only stable mesh IDs.
    std::vector<const Renderer*> meshes;
    meshes.reserve(casters.size());
    std::vector<State::Caster> eligible;
    eligible.reserve(casters.size());
    for (const auto* caster : casters) {
        if (!caster || !caster->geometry_) throw std::invalid_argument("Shadow casters must be live meshes");
        if (!caster->castsShadow()) continue;
        meshes.push_back(caster);
        State::Caster entry{caster->geometryId_, caster->transform.matrix()};
        const auto& material = caster->material;
        if (material.alphaCutoff > 0) {
            validateSurface(material, caster->lighting, caster->uvRegion);
            if (material.texture2D.image.isCubemap() ||
                (material.cubemap.image.valid() && !material.cubemap.image.isCubemap()))
                throw std::invalid_argument("Invalid cutout texture type");
            entry.cutoff = material.alphaCutoff;
            entry.opacity = material.opacity;
            entry.uv = material.spriteSheet.region(material.texture2D.image, caster->uvRegion);
            entry.surface = {material.texture2D.image.state_, material.texture2D.sampling,
                             material.texture2D.image.revision()};
            entry.cube = {material.cubemap.image.state_, material.cubemap.sampling,
                             material.cubemap.image.revision()};
        }
        eligible.push_back(std::move(entry));
    }

    if (eligible.empty()) {
        state_.reset();
        return;
    }
    if (!glad_glBindFramebuffer || !glGetString(GL_VERSION))
        throw std::logic_error("Preparing shadows requires a current Window");
    GLint layerLimit = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &layerLimit);
    layerLimit = std::min(layerLimit, scene.shadowLayerBudget);
    int layers = 0;
    std::vector<ShadowView> views;
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto* a, const auto* b) {
        return a->light.shadowPriority > b->light.shadowPriority;
    });
    for (const auto* candidate : candidates) {
        if (layers == layerLimit) break;
        const auto& entry = *candidate;
        if (resolution <= 0) throw std::invalid_argument("Shadow resolution must be positive");
        const auto view = makeShadowView(entry.id, entry.light, layers, bounds, resolution);
        const int faces = view.sixFaces ? 6 : 1;
        if (faces > layerLimit - layers) continue;
        views.push_back(view);
        layers += faces;
    }
    if (!layers) {
        state_.reset();
        return;
    }

    // Keep the allocated layer numbers, but match views to SSBO records in light ID order.
    std::sort(views.begin(), views.end(), [](const ShadowView& a, const ShadowView& b) {
        return a.id < b.id;
    });
    const bool resize = !state_ || state_->resolution != resolution || state_->layers != layers;
    const bool redrawAll = resize || !hasDepth || state_->casters != eligible;
    std::vector<std::pair<int, glm::mat4>> dirtyLayers;
    for (std::size_t i = 0; i < views.size(); ++i) {
        const auto& view = views[i];
        if (!redrawAll && i < state_->views.size()) {
            const auto& previous = state_->views[i];
            if (view.firstLayer == previous.firstLayer && view.sixFaces == previous.sixFaces &&
                view.projection == previous.projection && view.position == previous.position)
                continue;
        }
        for (int face = 0; face < (view.sixFaces ? 6 : 1); ++face) {
            dirtyLayers.emplace_back(view.firstLayer + face, view.faceMatrix(face));
        }
    }
    if (dirtyLayers.empty()) {
        state_->views = std::move(views);
        state_->scene = &scene;
        return;
    }

    if (resize) {
        GLint textureLimit = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &textureLimit);
        if (resolution > textureLimit)
            throw std::invalid_argument("Shadow resolution exceeds supported texture dimensions");

        auto next = std::make_unique<State>();
        next->depthShader = state_ ? state_->depthShader : ShaderCompiler::shadowDepth();
        {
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
        }
        next->resolution = resolution;
        next->layers = layers;
        state_ = std::move(next);
    }

    ScopedShadowPass restore;
    glBindFramebuffer(GL_FRAMEBUFFER, state_->framebuffer);
    glViewport(0, 0, resolution, resolution);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDepthRange(0.0, 1.0);
    glClearDepth(1.0);
    const auto& shader = *state_->depthShader.state_;
    glUseProgram(shader.program);
    glUniform1i(shader.location("surfaceTexture"), 0);
    glUniform1i(shader.location("surfaceCubemap"), 1);
    const auto cutoffLocation = shader.location("material.alphaCutoff");
    const auto modelLocation = shader.location("model");
    const auto viewLocation = shader.location("viewProjection");
    for (const auto& [layer, matrix] : dirtyLayers) {
        if (layer == state_->legacyLayer) state_->legacyLayer = -1;
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, state_->texture, 0, layer);
        glClear(GL_DEPTH_BUFFER_BIT);
        glUniformMatrix4fv(viewLocation, 1, GL_FALSE, glm::value_ptr(matrix));
        for (std::size_t i = 0; i < eligible.size(); ++i) {
            auto& caster = eligible[i];
            const auto& mesh = *meshes[i];
            if (!intersectsFrustum(matrix * caster.model, mesh.localCenter_, mesh.geometry_->halfExtent)) continue;
            GPUResourceManager::load(mesh);
            glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(caster.model));
            ScopedTextureBindings images;
            glUniform1f(cutoffLocation, caster.cutoff);
            if (caster.cutoff > 0) {
                glUniform1f(shader.location("material.opacity"), caster.opacity);
                caster.surface.bind(images, 0, shader.location("hasTexture2D"), false);
                caster.cube.bind(images, 1, shader.location("hasCubemap"), true);
                // A mask restored by this light view may have changed dimensions.
                if (mesh.material.spriteSheet.frameCount()) {
                    caster.uv = mesh.material.spriteSheet.region(mesh.material.texture2D.image, mesh.uvRegion);
                }
                glUniform2f(shader.location("uvOffset"), caster.uv.offset.x, caster.uv.offset.y);
                glUniform2f(shader.location("uvScale"), caster.uv.scale.x, caster.uv.scale.y);
            }
            mesh.geometry_->draw();
        }
    }
    state_->casters = std::move(eligible);
    state_->views = std::move(views);
    state_->scene = &scene;
}

void Shader::State::uploadUniforms(const Renderer& mesh, const glm::mat4& viewProjection,
                                   const glm::vec3& cameraPosition) const
{
    const auto model = mesh.transform.matrix();
    const GLint normalLocation = location("normalMatrix");
    glm::mat3 normalMatrix(1.0f);
    if (normalLocation >= 0) {
        // Transform has rotation and scale but no shear. Its inverse transpose
        // is R * inverse(S). A determinant threshold rejects valid small meshes.
        const auto scale = mesh.transform.scale.toGlm();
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
    glUniformMatrix4fv(location("viewProjection"), 1, GL_FALSE, glm::value_ptr(viewProjection));
    glUniformMatrix3fv(normalLocation, 1, GL_FALSE, glm::value_ptr(normalMatrix));
    const auto uv = mesh.material.spriteSheet.region(mesh.material.texture2D.image, mesh.uvRegion);
    glUniform2f(location("uvOffset"), uv.offset.x, uv.offset.y);
    glUniform2f(location("uvScale"), uv.scale.x, uv.scale.y);

    const auto setVector = [&](const char* name, const glm::vec3& value) {
        glUniform3fv(location(name), 1, glm::value_ptr(value));
    };
    setVector("material.baseColor", mesh.material.baseColor);
    setVector("material.ambientColor", mesh.material.ambientColor);
    setVector("material.diffuseColor", mesh.material.diffuseColor);
    setVector("material.specularColor", mesh.material.specularColor);
    glUniform1f(location("material.shininess"), mesh.material.shininess);
    glUniform1f(location("material.opacity"), mesh.material.opacity);

    glUniform1f(location("material.alphaCutoff"), mesh.material.alphaCutoff);
    setVector("material.emissiveColor", mesh.material.emissiveColor);
    glUniform1f(location("material.emissiveStrength"), mesh.material.emissiveStrength);
    glUniform1f(location("material.normalScale"), mesh.material.normalScale);
    glUniform1f(location("material.metallic"), mesh.material.metallic);
    glUniform1f(location("material.roughness"), mesh.material.roughness);
    glUniform1f(location("material.ambientOcclusion"), mesh.material.ambientOcclusion);

    setVector("cameraPosition", cameraPosition);
    setVector("lightDirection", mesh.lighting.direction);
    setVector("lightColor", mesh.lighting.color);
    setVector("lightAmbientColor", mesh.lighting.ambientColor);
}

void Renderer::draw(const glm::mat4& viewProjection, const glm::vec3& cameraPosition) const
{
    drawWithLighting(nullptr, viewProjection, cameraPosition);
}

void Renderer::draw(const SceneLighting& scene, const glm::mat4& viewProjection,
                    const glm::vec3& cameraPosition) const
{
    drawWithLighting(&scene, viewProjection, cameraPosition);
}

void Renderer::draw(const SceneLighting& scene, const DirectionalShadowMap& shadows) const
{
    draw(scene, shadows, activeViewer ? activeViewer->viewProjectionMatrix() : glm::mat4(1.0f),
         activeViewer ? activeViewer->transform.position.toGlm() : glm::vec3(0, 0, 5));
}

void Renderer::draw(const SceneLighting& scene, const DirectionalShadowMap& shadows,
                    const glm::mat4& viewProjection, const glm::vec3& cameraPosition) const
{
    drawWithLighting(&scene, viewProjection, cameraPosition, &shadows);
}

void Renderer::prepareSceneLights(const SceneLighting& scene, const DirectionalShadowMap* shadows)
{
    if (!validColor(scene.ambientColor))
        throw std::invalid_argument("Scene ambient color must be finite and nonnegative");
    GLint64 maxBytes = 0;
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxBytes);
    if (scene.size() > static_cast<std::size_t>(maxBytes) / sizeof(LightRecord))
        throw std::length_error("Scene lights exceed the GPU shader storage block size");

    const auto* map = shadows ? shadows->state_.get() : nullptr;
    std::size_t viewIndex = 0;
    auto& buffer = drawBuffer().lightBuffers[&scene];
    auto& records = buffer.pending;
    records.clear();
    records.reserve(scene.size());
    for (const auto& entry : scene.lights_) {
        const auto& light = entry.light;
        const bool positional = light.type == LightType::Point || light.type == LightType::Spot;
        const bool aimed = light.type == LightType::Directional || light.type == LightType::Spot;
        if (!aimed && !positional)
            throw std::invalid_argument("Unknown scene light type");
        if (!validColor(light.color) || !std::isfinite(light.intensity) || light.intensity < 0.0f)
            throw std::invalid_argument("Light color and intensity must be finite and nonnegative");

        glm::vec3 position(0.0f);
        float range = 0.0f;
        if (positional) {
            position = light.transform.position.toGlm();
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
                !std::isfinite(light.range) || light.range <= 0.0f)
                throw std::invalid_argument("Point and spot lights need a finite position and positive range");
            range = light.range;
        }
        const auto direction = aimed ? Math::rotate({0.0f, 0.0f, -1.0f}, light.transform.rotation).toGlm()
                                     : glm::vec3(0.0f);

        glm::vec4 cone(0.0f);
        if (light.type == LightType::Spot) {
            const float inner = light.innerAngleDegrees;
            const float outer = light.outerAngleDegrees;
            if (!std::isfinite(inner) || !std::isfinite(outer) || inner < 0.0f || inner >= outer || outer > 90.0f)
                throw std::invalid_argument("Spot half angles must satisfy 0 <= inner < outer <= 90 degrees");
            cone = {Math::cos(Math::radians(inner)), Math::cos(Math::radians(outer)), 0.0f, 0.0f};
        }
        LightRecord record{glm::vec4(position, static_cast<float>(light.type)), glm::vec4(direction, range),
                           glm::vec4(light.color, light.intensity), cone};
        // Views and lights both preserve insertion order. Missing or stale views leave lighting unshadowed.
        if (map && map->scene == &scene && shadowsEnabled(light)) {
            while (viewIndex < map->views.size() && map->views[viewIndex].id < entry.id) ++viewIndex;
            if (viewIndex < map->views.size()) {
                const auto& view = map->views[viewIndex];
                if (view.id == entry.id && view.matches(light)) {
                    const float layer = static_cast<float>(view.firstLayer + 1);
                    record.shadowSettings = {view.sixFaces ? -layer : layer, light.shadowStrength,
                                             light.shadowBias, static_cast<float>(light.shadowFilterRadius)};
                    record.shadowMatrix = view.projection;
                }
            }
        }
        records.push_back(record);
    }

    const auto bytes = records.size() * sizeof(LightRecord);
    if (buffer.gpu.name() && buffer.records.size() == records.size() &&
        (!bytes || std::memcmp(buffer.records.data(), records.data(), bytes) == 0)) return;
    // Keep a valid binding even for an empty scene. The shader uses sceneLightCount.
    const LightRecord empty{glm::vec4(0), glm::vec4(0), glm::vec4(0), glm::vec4(0)};
    if (records.empty()) buffer.gpu.upload(&empty, sizeof(empty));
    else buffer.gpu.upload(records.data(), bytes);
    buffer.records.swap(records);
}

void Renderer::uploadSceneLighting(const Shader::State& shader, const SceneLighting* scene) const
{
    glUniform3fv(shader.location("sceneAmbientColor"), 1,
                 glm::value_ptr(scene ? scene->ambientColor : lighting.ambientColor));
    GLint count = scene ? static_cast<GLint>(scene->size()) : -1;
    // GLSL 330 assets may still declare bounded light arrays.
    if (shader.legacyLimit && count > 0) {
        count = std::min(count, shader.legacyLimit);
        const auto& records = drawBuffer().lightBuffers.at(scene).records;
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

void Renderer::drawWithLighting(const SceneLighting* scene, const glm::mat4& viewProjection,
                                const glm::vec3& cameraPosition, const DirectionalShadowMap* shadows,
                                bool buffered) const
{
    if (!buffered && !visibleIn(viewProjection)) return;
    auto* hierarchy = geometry_->frustumCulling ? HiZ::current() : nullptr;
    HiZ::Bounds bounds;
    if (hierarchy) {
        bounds = hierarchy->project(viewProjection * transform.matrix(), localCenter_, geometry_->halfExtent);
        if (hierarchy->hidden(bounds)) return;
    }
    GPUResourceManager::load(*this);
    windowPresentation::drawBackgroundIfPending();
    validateSurface(material, lighting, uvRegion);
    const auto& surface = material.texture2D;
    const auto& cube = material.cubemap;
    if (surface.image.isCubemap())
        throw std::invalid_argument("material.texture2D requires an image loaded with Texture::load2D");
    if (cube.image.valid() && !cube.image.isCubemap())
        throw std::invalid_argument("material.cubemap requires an image loaded with Texture::loadCubemap");

    Shader shader = material.shader;
    if (!shader.valid())
        shader = type_ == RenderType::TwoD ? ShaderCompiler::builtin2D() : ShaderCompiler::builtin3D();
    const auto& state = *shader.state_;
    // Reloads can change the grid dimensions. Resolve the image only after both
    // camera tests, before computing the UV uniforms for the first visible frame.
    if (material.spriteSheet.frameCount() && state.location("surfaceTexture") >= 0 &&
        !GPUResourceManager::isResident(surface.image))
        GPUResourceManager::load(surface.image);
    if (scene && !buffered) prepareSceneLights(*scene, shadows);
    ScopedStorageBinding lightBinding(0, scene && state.sceneBuffer ?
        drawBuffer().lightBuffers.at(scene).gpu.name() : 0);
    state.uploadUniforms(*this, viewProjection, cameraPosition);
    uploadSceneLighting(state, scene);

    // Different sampler types must use distinct units, even when one image is absent.
    const GLint textureLocation = state.location("surfaceTexture");
    const GLint cubeLocation = state.location("surfaceCubemap");
    const GLint shadowLocation = state.location("directionalShadowMap");
    const GLint layersLocation = state.location("shadowMaps");
    const GLint settingsLocation = state.location("shadowSettings[0]");
    const GLint matricesLocation = state.location("shadowMatrices[0]");
    GLint shadowIndex = -1;
    int legacyLayer = -1;
    auto* map = shadows ? shadows->state_.get() : nullptr;
    const bool receives = scene && material.receiveShadows && type_ == RenderType::ThreeD &&
                          map && map->scene == scene;
    const bool useLayers = receives && layersLocation >= 0;
    glUniform1i(state.location("receiveShadows"), receives);
    if (scene && scene->size() && (shadowLocation >= 0 || settingsLocation >= 0 || matricesLocation >= 0)) {
        const auto& records = drawBuffer().lightBuffers.at(scene).records;
        const auto limit = state.legacyLimit ? state.legacyLimit : static_cast<int>(SceneLighting::legacyLightCount);
        const int count = std::min(static_cast<int>(records.size()), limit);
        std::array<glm::vec4, SceneLighting::legacyLightCount> settings;
        std::array<glm::mat4, SceneLighting::legacyLightCount> matrices;
        for (int i = 0; i < count; ++i) {
            settings[i] = receives ? records[i].shadowSettings : glm::vec4(0);
            matrices[i] = records[i].shadowMatrix;
            if (shadowLocation >= 0 && shadowIndex < 0 && settings[i].x > 0 &&
                scene->lights_[i].light.type == LightType::Directional) {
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
        if (slot.image.isCubemap()) throw std::invalid_argument(std::string(name) + " requires a 2D image");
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
    ScopedTransparency blending(usesBlending());
    geometry_->draw();
    if (hierarchy) hierarchy->recordDraw(bounds);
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

Renderer Renderer::rectangle(float width, float height)
{
    positive(width);
    positive(height);
    Mesh mesh;
    mesh.face({{-width/2, -height/2, 0}, {width/2, -height/2, 0},
               {width/2, height/2, 0}, {-width/2, height/2, 0}}, quadUV);
    return mesh.renderer(RenderType::TwoD);
}

Renderer Renderer::triangle(float side)
{
    positive(side);
    const float height = side * std::sqrt(3.0f) / 2.0f;
    Mesh mesh;
    mesh.face({{-side/2, -height/3, 0}, {side/2, -height/3, 0}, {0, 2*height/3, 0}}, {{0,0}, {1,0}, {0.5f,1}});
    return mesh.renderer(RenderType::TwoD);
}

Renderer Renderer::cube(float side)
{
    positive(side);
    const float h = side / 2;
    const glm::vec3 p[] = {{-h,-h,-h}, {h,-h,-h}, {h,h,-h}, {-h,h,-h},
                           {-h,-h,h}, {h,-h,h}, {h,h,h}, {-h,h,h}};
    Mesh mesh;
    mesh.face({p[4],p[5],p[6],p[7]}, quadUV);
    mesh.face({p[1],p[0],p[3],p[2]}, quadUV);
    mesh.face({p[5],p[1],p[2],p[6]}, quadUV);
    mesh.face({p[0],p[4],p[7],p[3]}, quadUV);
    mesh.face({p[3],p[7],p[6],p[2]}, quadUV);
    mesh.face({p[0],p[1],p[5],p[4]}, quadUV);
    return mesh.renderer();
}

Renderer Renderer::prism(float radius, float depth, unsigned int sides)
{
    positive(radius);
    positive(depth);
    if (sides < 3 || sides > 4096)
        throw std::invalid_argument("Prism side count must be between 3 and 4096");
    Mesh mesh;
    for (unsigned int i = 0; i < sides; ++i) {
        const float a = glm::half_pi<float>() + glm::two_pi<float>() * i / sides;
        const float b = glm::half_pi<float>() + glm::two_pi<float>() * (i + 1) / sides;
        const glm::vec3 frontA{radius * std::cos(a), radius * std::sin(a), depth/2};
        const glm::vec3 frontB{radius * std::cos(b), radius * std::sin(b), depth/2};
        const glm::vec3 backA{frontA.x, frontA.y, -depth/2};
        const glm::vec3 backB{frontB.x, frontB.y, -depth/2};
        const Vector2 capA{0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a)};
        const Vector2 capB{0.5f + 0.5f * std::cos(b), 0.5f + 0.5f * std::sin(b)};
        mesh.face({{0,0,depth/2}, frontA, frontB}, {{0.5f,0.5f}, capA, capB});
        mesh.face({{0,0,-depth/2}, backB, backA},
                  {{0.5f,0.5f}, {1.0f-capB.x,capB.y}, {1.0f-capA.x,capA.y}});
        mesh.face({backA, backB, frontB, frontA}, quadUV);
    }
    return mesh.renderer();
}
