#include "private/opengl/storageBuffer.hpp"

#include <stdexcept>

StorageBuffer::~StorageBuffer()
{
    if (name_) glDeleteBuffers(1, &name_);
}

void StorageBuffer::upload(const void* data, std::size_t bytes)
{
    GLint64 limit = 0;
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &limit);
    if (!bytes || bytes > static_cast<std::size_t>(limit))
        throw std::length_error("Shader storage requires a nonempty buffer within the GPU block size limit");
    if (!name_) glGenBuffers(1, &name_);
    if (!name_) throw std::runtime_error("Could not create shader storage buffer");
    GLint previous = 0;
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING, &previous);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, name_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(bytes), data, GL_DYNAMIC_DRAW);
    GLint64 allocated = 0;
    glGetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER, GL_BUFFER_SIZE, &allocated);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, previous);
    if (allocated != static_cast<GLint64>(bytes))
        throw std::runtime_error("Failed to allocate shader storage buffer");
}

ScopedStorageBinding::ScopedStorageBinding(GLuint index, GLuint name) : index_(index), active_(name != 0)
{
    if (!active_) return;
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING, &previous_);
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, index, &indexed_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, index, name);
}

ScopedStorageBinding::~ScopedStorageBinding()
{
    if (!active_) return;
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, index_, indexed_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, previous_);
}
