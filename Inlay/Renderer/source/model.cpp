#include "renderer.hpp"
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
