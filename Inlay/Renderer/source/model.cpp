#include "private/model.hpp"
#include "private/backend.hpp"
#include "renderer.hpp"
#include <assimp/DefaultIOSystem.h>
#include <assimp/GltfMaterial.h>
#include <filesystem>
#include <map>
#include <cmath>
#include <functional>
#include <set>
#include "util.hpp"
#include "assets.hpp"

#include <assimp/Importer.hpp>
#include <assimp/MemoryIOWrapper.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
// Assimp's default memory handler matches a filename prefix, so its fallback
// .mtl request can read the OBJ again. Only expose the exact OBJ filename.
constexpr auto modelName = AI_MEMORYIO_MAGIC_FILENAME ".obj";

class ModelInput final : public Assimp::MemoryIOSystem {
public:
    explicit ModelInput(const std::vector<std::uint8_t>& bytes)
        : MemoryIOSystem(bytes.data(), bytes.size(), nullptr) {}

    bool Exists(const char* path) const override
    {
        return std::string_view(path) == modelName;
    }

    Assimp::IOStream* Open(const char* path, const char* mode) override
    {
        return Exists(path) ? MemoryIOSystem::Open(path, mode) : nullptr;
    }
};

struct ModelGeometry {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
    std::vector<Vector2> uv;
    std::vector<unsigned int> indices;
    bool hasUV = false;
};

void appendMesh(ModelGeometry& output, const aiMesh& mesh, const aiMatrix4x4& transform)
{
    if (!(mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) return;
    if (!mesh.HasNormals()) throw std::runtime_error("Missing triangle normals");
    if (mesh.mNumVertices > std::numeric_limits<unsigned int>::max() - output.positions.size())
        throw std::runtime_error("Too many vertices");

    const auto base = static_cast<unsigned int>(output.positions.size());
    aiMatrix3x3 normalMatrix(transform);
    const bool mirrored = normalMatrix.Determinant() < 0;
    normalMatrix.Inverse().Transpose();
    const bool textured = mesh.HasTextureCoords(0);
    output.hasUV |= textured;
    for (unsigned int i = 0; i < mesh.mNumVertices; ++i) {
        const auto point = transform * mesh.mVertices[i];
        const auto normal = normalMatrix * mesh.mNormals[i];
        const auto uv = textured ? mesh.mTextureCoords[0][i] : aiVector3D();
        output.positions.emplace_back(point.x, point.y, point.z);
        output.normals.emplace_back(normal.x, normal.y, normal.z);
        output.uv.push_back({uv.x, uv.y});
    }
    for (unsigned int i = 0; i < mesh.mNumFaces; ++i) {
        const auto& face = mesh.mFaces[i];
        if (face.mNumIndices != 3) throw std::runtime_error("Could not triangulate a face");
        output.indices.push_back(base + face.mIndices[0]);
        output.indices.push_back(base + face.mIndices[mirrored ? 2 : 1]);
        output.indices.push_back(base + face.mIndices[mirrored ? 1 : 2]);
    }
}

// Keep the imported hierarchy alive through traversal. Bake each occurrence into
// model space so the resulting renderer can use a single object transform.
void appendNode(ModelGeometry& output, const aiScene& scene, const aiNode& node,
                const aiMatrix4x4& parent)
{
    const auto transform = parent * node.mTransformation;
    for (unsigned int i = 0; i < node.mNumMeshes; ++i)
        appendMesh(output, *scene.mMeshes[node.mMeshes[i]], transform);
    for (unsigned int i = 0; i < node.mNumChildren; ++i)
        appendNode(output, scene, *node.mChildren[i], transform);
}

ModelGeometry loadGeometry(const std::string& filename)
{
    const auto path = Assets::resolve(filename);
    auto extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension != ".obj") throw std::invalid_argument("Expected a static .obj model");

    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Cannot open model");
    const auto size = file.tellg();
    if (size <= 0 || size > std::numeric_limits<int>::max())
        throw std::runtime_error("Empty or oversized model");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size))
        throw std::runtime_error("Cannot read model");

    // The importer owns this memory-only IO handler. OBJ sidecar references
    // cannot open arbitrary files. Materials come from the renderer.
    Assimp::Importer importer;
    importer.SetIOHandler(new ModelInput(bytes));
    const auto flags = aiProcess_Triangulate | aiProcess_GenNormals | aiProcess_JoinIdenticalVertices |
                       aiProcess_SortByPType | aiProcess_ValidateDataStructure;
    const auto* scene = importer.ReadFile(modelName, flags);
    if (!scene || !scene->mRootNode) throw std::runtime_error(importer.GetErrorString());

    ModelGeometry geometry;
    appendNode(geometry, *scene, *scene->mRootNode, aiMatrix4x4());
    if (geometry.indices.empty()) throw std::runtime_error("Model contains no triangle faces");
    if (!geometry.hasUV) geometry.uv.clear();
    return geometry;
}
}

Renderer Renderer::loadModel(const std::string& filename)
{
    try {
        const auto mesh = loadGeometry(filename);
        return Renderer(mesh.positions, mesh.indices, mesh.normals, RenderType::ThreeD, mesh.uv);
    } catch (const std::exception& error) {
        throw std::runtime_error("Model '" + filename + "': " + error.what());
    }
}

namespace {
namespace fs = std::filesystem;

// Assimp sees a basename and resolves sidecars against this virtual directory.
class AssetInput final : public Assimp::DefaultIOSystem {
public:
    explicit AssetInput(fs::path directory) : directory_(std::move(directory)) {}

    bool Exists(const char* path) const override
    {
        return fs::is_regular_file(Assets::resolve((directory_ / fs::u8path(path)).u8string()));
    }

    Assimp::IOStream* Open(const char* path, const char* mode) override
    {
        if (std::string_view(mode).find_first_of("wa+") != std::string_view::npos) return nullptr;
        const auto file = Assets::resolve((directory_ / fs::u8path(path)).u8string());
        return Assimp::DefaultIOSystem::Open(file.u8string().c_str(), mode);
    }

private:
    fs::path directory_;
};

Transform localPose(const aiNode& node)
{
    aiVector3D scale, position;
    aiQuaternion rotation;
    node.mTransformation.Decompose(scale, rotation, position);
    Transform result{{position.x, position.y, position.z},
                     {rotation.w, rotation.x, rotation.y, rotation.z},
                     {scale.x, scale.y, scale.z}};
    const auto matrix = result.matrix();
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            const float value = node.mTransformation[row][col];
            if (std::abs(matrix[col][row] - value) > 0.0001f * std::max(1.f, std::abs(value)))
                throw std::runtime_error("Unsupported shear on node " + std::string(node.mName.C_Str()));
        }
    }
    return result;
}

using NodeNames = std::map<std::string, std::size_t>;

std::size_t resolveNode(const NodeNames& names, const aiString& name)
{
    const auto found = names.find(name.C_Str());
    if (found == names.end() || !found->second)
        throw std::runtime_error("Missing or ambiguous animation node: " + std::string(name.C_Str()));
    return found->second;
}

Vector convertKey(aiVector3D v)
{
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        throw std::runtime_error("Nonfinite animation key");
    return {v.x, v.y, v.z};
}

Quaternion convertKey(aiQuaternion q)
{
    return Math::normalize(Quaternion{q.w, q.x, q.y, q.z});
}

template<class T, class K>
void readKeys(std::vector<ModelRig::Key<T>>& output, const K* keys, unsigned count, double rate)
{
    output.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        const auto& key = keys[i];
        const float seconds = static_cast<float>(key.mTime / rate);
        if (!std::isfinite(seconds) || (!output.empty() && seconds <= output.back().time))
            throw std::runtime_error("Animation key times must increase");
        output.push_back({seconds, convertKey(key.mValue), key.mInterpolation == aiAnimInterpolation_Step});
    }
}

std::shared_ptr<const ModelRig> readRig(const aiScene& scene, const NodeNames& names,
    const std::vector<ModelNode>& nodes, const std::map<std::size_t, const aiMesh*>& skins)
{
    if (skins.empty() && !scene.mNumAnimations) return {};
    auto rig = std::make_shared<ModelRig>();
    for (const auto& node : nodes) rig->rest.push_back(node.local);
    for (const auto& [index, mesh] : skins) {
        ModelRig::Skin skin{index, {}};
        for (unsigned i = 0; i < mesh->mNumBones; ++i) {
            const auto& bone = *mesh->mBones[i];
            glm::mat4 bind(1);
            for (int r = 0; r < 4; ++r) {
                for (int c = 0; c < 4; ++c) {
                    bind[c][r] = bone.mOffsetMatrix[r][c];
                    if (!std::isfinite(bind[c][r])) throw std::runtime_error("Invalid inverse bind");
                }
            }
            skin.joints.push_back({resolveNode(names, bone.mName), bind});
        }
        rig->skins.push_back(std::move(skin));
    }
    std::set<std::string> used;
    std::set<std::size_t> targets;
    for (unsigned i = 0; i < scene.mNumAnimations; ++i) {
        const auto& anim = *scene.mAnimations[i];
        if (!anim.mNumChannels) continue;
        const double rate = anim.mTicksPerSecond > 0 ? anim.mTicksPerSecond : 1;
        ModelRig::Clip clip{anim.mName.C_Str(), static_cast<float>(anim.mDuration / rate), {}};
        if (!std::isfinite(clip.duration) || clip.duration < 0)
            throw std::runtime_error("Invalid animation duration");
        if (clip.name.empty()) clip.name = "Clip" + std::to_string(i + 1);
        const auto base = clip.name;
        for (unsigned n = 2; !used.insert(clip.name).second; ++n)
            clip.name = base + "_" + std::to_string(n);
        for (unsigned j = 0; j < anim.mNumChannels; ++j) {
            const auto& channel = *anim.mChannels[j];
            ModelRig::Track track;
            track.node = resolveNode(names, channel.mNodeName);
            targets.insert(track.node);
            readKeys(track.positions, channel.mPositionKeys, channel.mNumPositionKeys, rate);
            readKeys(track.rotations, channel.mRotationKeys, channel.mNumRotationKeys, rate);
            readKeys(track.scales, channel.mScalingKeys, channel.mNumScalingKeys, rate);
            clip.tracks.push_back(std::move(track));
        }
        rig->clips.push_back(std::move(clip));
    }
    rig->targets.assign(targets.begin(), targets.end());
    return rig;
}

TextureWrap wrap(aiTextureMapMode mode)
{
    if (mode == aiTextureMapMode_Mirror) return TextureWrap::MirroredRepeat;
    if (mode == aiTextureMapMode_Wrap) return TextureWrap::Repeat;
    return TextureWrap::ClampToEdge;
}
}

std::vector<ModelNode> ModelImporter::load(const std::string& filename)
{
    const auto path = Assets::resolve(filename);
    auto ext = path.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext != ".glb" && ext != ".gltf" && ext != ".obj")
        throw std::invalid_argument("Expected .gltf, .glb or .obj");
    const auto folder = path.parent_path().lexically_relative(fs::weakly_canonical(Assets::root()));
    Assimp::Importer importer;
    importer.SetIOHandler(new AssetInput(folder));
    // Coincident glTF vertices can carry different skin weights.
    const auto flags = aiProcess_Triangulate | aiProcess_GenNormals | aiProcess_SortByPType |
                       aiProcess_ValidateDataStructure | (ext == ".obj" ? aiProcess_JoinIdenticalVertices : 0);
    const auto* scene = importer.ReadFile(path.filename().u8string(), flags);
    if (!scene || !scene->mRootNode) throw std::runtime_error(importer.GetErrorString());

    auto surface = [&](const aiMaterial& source) {
        Material result;
        auto map = [&](aiTextureType type) {
            TextureBinding slot;
            aiString uri;
            unsigned uv = 0;
            aiTextureMapMode modes[3]{};
            if (source.GetTexture(type, 0, &uri, nullptr, &uv, nullptr, nullptr, modes) != AI_SUCCESS)
                return slot;
            if (uv != 0) throw std::runtime_error("Only TEXCOORD_0 is supported");
            slot.sampling.wrapU = wrap(modes[0]);
            slot.sampling.wrapV = wrap(modes[1]);
            const std::string name = uri.C_Str();
            if (!name.empty() && name.front() == '*') {
                const auto index = std::stoul(name.substr(1));
                if (index >= scene->mNumTextures) throw std::runtime_error("Missing embedded texture");
                const auto& image = *scene->mTextures[index];
                if (image.mHeight) throw std::runtime_error("Expected encoded embedded image");
                slot.image = Texture::embedded(filename, index,
                    reinterpret_cast<const unsigned char*>(image.pcData), image.mWidth);
            } else {
                slot.image = Texture::load2D((folder / fs::u8path(name)).u8string());
            }
            return slot;
        };

        aiColor4D color(1, 1, 1, 1);
        if (source.Get(AI_MATKEY_BASE_COLOR, color) != AI_SUCCESS)
            source.Get(AI_MATKEY_COLOR_DIFFUSE, color);
        result.baseColor = {color.r, color.g, color.b};
        source.Get(AI_MATKEY_METALLIC_FACTOR, result.metallic);
        source.Get(AI_MATKEY_ROUGHNESS_FACTOR, result.roughness);
        source.Get(AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0), result.normalScale);
        aiColor3D emission;
        if (source.Get(AI_MATKEY_COLOR_EMISSIVE, emission) == AI_SUCCESS)
            result.emissiveColor = {emission.r, emission.g, emission.b};
        aiString alpha;
        source.Get(AI_MATKEY_GLTF_ALPHAMODE, alpha);
        result.ignoreTextureAlpha = std::string_view(alpha.C_Str()) == "OPAQUE";
        if (!result.ignoreTextureAlpha) source.Get(AI_MATKEY_OPACITY, result.opacity);
        if (std::string_view(alpha.C_Str()) == "MASK")
            source.Get(AI_MATKEY_GLTF_ALPHACUTOFF, result.alphaCutoff);
        result.texture2D = map(aiTextureType_BASE_COLOR);
        if (!result.texture2D.image.valid()) result.texture2D = map(aiTextureType_DIFFUSE);
        result.metallicMap = map(aiTextureType_METALNESS);
        result.roughnessMap = map(aiTextureType_DIFFUSE_ROUGHNESS);
        result.packedMetalRough = ext != ".obj" && result.metallicMap.image.valid();
        result.normalMap = map(aiTextureType_NORMALS);
        result.occlusionMap = map(aiTextureType_LIGHTMAP);
        result.emissiveMap = map(aiTextureType_EMISSIVE);
        return result;
    };

    // Weak entries keep no GPU resources alive after the last instance goes away.
    struct Cached {
        std::weak_ptr<Renderer::Geometry> geometry;
        glm::vec3 center, halfExtent;
        std::uint64_t id;
    };
    static std::map<std::pair<fs::path, unsigned>, Cached> cache;
    for (auto it = cache.begin(); it != cache.end();) {
        if (it->second.geometry.expired()) it = cache.erase(it);
        else ++it;
    }
    std::map<unsigned, Material> materials;
    auto instance = [&](unsigned index) {
        const auto& source = *scene->mMeshes[index];
        auto& cached = cache[{path, index}];
        Renderer mesh;
        mesh.geometry_ = cached.geometry.lock();
        if (mesh.geometry_) {
            mesh.localCenter_ = cached.center;
            mesh.halfExtent_ = cached.halfExtent;
            mesh.geometryId_ = cached.id;
        } else {
            ModelGeometry data;
            appendMesh(data, source, aiMatrix4x4());
            if (!data.hasUV) data.uv.clear();
            mesh = Renderer(data.positions, data.indices, data.normals, RenderType::ThreeD, data.uv);
            if (source.HasBones()) {
                std::vector<Renderer::Influence> weights(source.mNumVertices);
                for (unsigned j = 0; j < source.mNumBones; ++j) {
                    const auto& bone = *source.mBones[j];
                    for (unsigned k = 0; k < bone.mNumWeights; ++k) {
                        const auto& w = bone.mWeights[k];
                        if (!std::isfinite(w.mWeight) || w.mWeight < 0)
                            throw std::runtime_error("Invalid skin weight");
                        auto& v = weights.at(w.mVertexId);
                        int weakest = 0;
                        for (int n = 1; n < 4; ++n)
                            if (v.weights[n] < v.weights[weakest]) weakest = n;
                        if (w.mWeight > v.weights[weakest]) {
                            v.joints[weakest] = j;
                            v.weights[weakest] = w.mWeight;
                        }
                    }
                }
                for (auto& v : weights) {
                    const auto sum = glm::dot(v.weights, glm::vec4(1));
                    if (!(sum > 0) || !std::isfinite(sum))
                        throw std::runtime_error("Skinned vertex has no usable weights");
                    v.weights /= sum;
                }
                mesh.attachWeights(std::move(weights), source.mNumBones);
            }
            cached = {mesh.geometry_, mesh.localCenter_, mesh.halfExtent_, mesh.geometryId_};
        }
        const auto material = source.mMaterialIndex;
        if (!materials.count(material)) materials.emplace(material, surface(*scene->mMaterials[material]));
        mesh.material = materials.at(material);
        return mesh;
    };

    NodeNames names;
    std::map<std::size_t, const aiMesh*> skins;
    std::vector<ModelNode> nodes;
    nodes.push_back({path.stem().u8string(), {}, 0, {}});
    std::function<void(const aiNode&, std::size_t)> visit;
    visit = [&](const aiNode& node, std::size_t parent) {
        const auto id = nodes.size();
        auto [it, unique] = names.emplace(node.mName.C_Str(), id);
        if (!unique) it->second = 0;
        nodes.push_back({node.mName.C_Str(), localPose(node), parent, {}});
        for (unsigned i = 0; i < node.mNumMeshes; ++i) {
            const auto index = node.mMeshes[i];
            const auto& mesh = *scene->mMeshes[index];
            if (!(mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) continue;
            if (mesh.HasBones()) skins.emplace(node.mNumMeshes == 1 ? id : nodes.size(), &mesh);
            if (node.mNumMeshes == 1) nodes[id].mesh = instance(index);
            else nodes.push_back({mesh.mName.C_Str(), {}, id, instance(index)});
        }
        for (unsigned i = 0; i < node.mNumChildren; ++i) visit(*node.mChildren[i], id);
    };
    visit(*scene->mRootNode, 0);
    if (materials.empty()) throw std::runtime_error("Model contains no triangles");
    if (!skins.empty() || scene->mNumAnimations) {
        static std::map<fs::path, std::weak_ptr<const ModelRig>> rigs;
        for (auto it = rigs.begin(); it != rigs.end();) {
            if (it->second.expired()) it = rigs.erase(it);
            else ++it;
        }
        auto& shared = rigs[path];
        auto& rig = nodes.front().rig;
        rig = shared.lock();
        if (!rig) {
            rig = readRig(*scene, names, nodes, skins);
            shared = rig;
        }
        if (rig->rest.size() != nodes.size())
            throw std::runtime_error("Model changed while instances were in use");
    }
    return nodes;
}
