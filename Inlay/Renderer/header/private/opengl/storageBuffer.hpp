#pragma once

#include <glad/gl.h>
#include <cstddef>

// The renderer and compute dispatches share the context's storage buffer bindings.
class StorageBuffer {
public:
    StorageBuffer() = default;
    StorageBuffer(const StorageBuffer&) = delete;
    StorageBuffer& operator=(const StorageBuffer&) = delete;
    ~StorageBuffer();

    GLuint name() const noexcept { return name_; }
    void upload(const void* data, std::size_t bytes);

private:
    GLuint name_ = 0;
};

class ScopedStorageBinding {
public:
    ScopedStorageBinding(GLuint index, GLuint name);
    ~ScopedStorageBinding();
    ScopedStorageBinding(const ScopedStorageBinding&) = delete;
    ScopedStorageBinding& operator=(const ScopedStorageBinding&) = delete;

private:
    GLuint index_;
    bool active_;
    GLint previous_ = 0;
    GLint indexed_ = 0;
};
