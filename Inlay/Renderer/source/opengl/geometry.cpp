#include "private/opengl/geometry.hpp"
#include "private/opengl/device.hpp"
#include "private/opengl/program.hpp"
#include "private/opengl/storageBuffer.hpp"
#include "skinShader.hpp"

#include <algorithm>
#include <stdexcept>

namespace graphics {
struct GlGeometry final : Geometry {
    StorageBuffer rest, weights, bones;
    std::shared_ptr<Program> skin;
    std::uint64_t lastPose = 0;
    GLuint vao = 0, vbo = 0, ebo = 0;
    std::size_t vertexCount = 0;
    GLsizei indexCount = 0;

    ~GlGeometry() override
    {
        if (vao) glDeleteVertexArrays(1, &vao);
        if (ebo) glDeleteBuffers(1, &ebo);
        if (vbo) glDeleteBuffers(1, &vbo);
    }
};


Handle<Geometry> OpenGL::uploadGeometry(const std::vector<Vertex>& vertices,
                                const std::vector<unsigned>& indices,
                                const std::vector<Influence>& influences, std::size_t joints)
{
    auto pending = std::make_unique<GlGeometry>();
    pending->vertexCount = vertices.size();
    pending->indexCount = static_cast<GLsizei>(indices.size());
    if (!influences.empty()) {
        static_assert(sizeof(Vertex) == 32 && sizeof(Influence) == 32);
        static std::weak_ptr<Program> program;
        pending->skin = program.lock();
        if (!pending->skin) {
            pending->skin = compile({}, {}, "GPU skinning", {}, builtinShaders::skinCompute);
            program = pending->skin;
        }
        pending->rest.upload(vertices.data(), vertices.size() * sizeof(Vertex));
        pending->weights.upload(influences.data(), influences.size() * sizeof(Influence));
        pending->bones.upload(nullptr, joints * sizeof(glm::mat4));
    }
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
    return pending;
}

void drawGeometry(const MeshDraw& draw)
{
    auto& buffers = static_cast<GlGeometry&>(draw.geometry);
    // Instances share one output VBO. Recompute only if its last writer used another pose.
    if (!draw.palette.empty() && buffers.lastPose != draw.pose) {
        buffers.bones.upload(draw.palette.data(), draw.palette.size() * sizeof(glm::mat4));
        ScopedStorageBinding source(0, buffers.rest.name());
        ScopedStorageBinding weights(1, buffers.weights.name());
        ScopedStorageBinding bones(2, buffers.bones.name());
        ScopedStorageBinding output(3, buffers.vbo);
        GLint previous = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
        glUseProgram(static_cast<const GlProgram&>(*buffers.skin).program);
        const auto groups = (buffers.vertexCount + 127) / 128;
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glDispatchCompute(static_cast<GLuint>(std::min<std::size_t>(groups, 65535)), 1, 1);
        glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
        glUseProgram(previous);
        buffers.lastPose = draw.pose;
    }
    glBindVertexArray(buffers.vao);
    glDrawElements(GL_TRIANGLES, buffers.indexCount, GL_UNSIGNED_INT, nullptr);
}
}
