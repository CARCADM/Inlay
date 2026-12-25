#include "private/backend.hpp"
#include "private/opengl/device.hpp"
#include "texture.hpp"

#include <glad/gl.h>
#include <map>
#include <stdexcept>
#include <tuple>

namespace {
GLint wrapMode(TextureWrap wrap)
{
    switch (wrap) {
    case TextureWrap::Repeat: return GL_REPEAT;
    case TextureWrap::MirroredRepeat: return GL_MIRRORED_REPEAT;
    case TextureWrap::ClampToEdge: return GL_CLAMP_TO_EDGE;
    }
    return GL_CLAMP_TO_EDGE;
}

GLint minFilter(const TextureSampling& sampling)
{
    const bool linear = sampling.minFilter == TextureFilter::Linear;
    switch (sampling.mipmap) {
    case MipmapFilter::Nearest: return linear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
    case MipmapFilter::Linear: return linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
    case MipmapFilter::Disabled: break;
    }
    return linear ? GL_LINEAR : GL_NEAREST;
}
}

namespace graphics {
struct GlImage final : Image {
    using SamplerKey = std::tuple<TextureWrap, TextureWrap, TextureWrap, TextureFilter, TextureFilter, MipmapFilter>;
    std::map<SamplerKey, GLuint> samplers;
    GLuint id = 0;
    GLenum target;

    ~GlImage() override
    {
        for (const auto& sampler : samplers) glDeleteSamplers(1, &sampler.second);
        if (id) glDeleteTextures(1, &id);
    }

    GLuint sampler(const TextureSampling& settings)
    {
        const SamplerKey key{settings.wrapU, settings.wrapV, settings.wrapW, settings.minFilter,
                             settings.magFilter, settings.mipmap};
        auto& handle = samplers[key];
        if (handle) return handle;
        glGenSamplers(1, &handle);
        if (!handle) throw std::runtime_error("Could not create a texture sampler");
        glSamplerParameteri(handle, GL_TEXTURE_WRAP_S, wrapMode(settings.wrapU));
        glSamplerParameteri(handle, GL_TEXTURE_WRAP_T, wrapMode(settings.wrapV));
        glSamplerParameteri(handle, GL_TEXTURE_WRAP_R, wrapMode(settings.wrapW));
        glSamplerParameteri(handle, GL_TEXTURE_MIN_FILTER, minFilter(settings));
        glSamplerParameteri(handle, GL_TEXTURE_MAG_FILTER,
                            settings.magFilter == TextureFilter::Linear ? GL_LINEAR : GL_NEAREST);
        return handle;
    }
};


int OpenGL::maximumImageSize(bool cube)
{
    GLint size = 0;
    glGetIntegerv(cube ? GL_MAX_CUBE_MAP_TEXTURE_SIZE : GL_MAX_TEXTURE_SIZE, &size);
    return size;
}

Handle<Image> OpenGL::uploadImage(int width, int height, int levels, bool cube,
                          const std::array<const unsigned char*, 6>& faces, const std::string& label)
{
    auto image = std::make_unique<GlImage>();
    const GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    image->target = target;
    GLint previous = 0;
    glGetIntegerv(cube ? GL_TEXTURE_BINDING_CUBE_MAP : GL_TEXTURE_BINDING_2D, &previous);
    glGenTextures(1, &image->id);
    if (!image->id) throw std::runtime_error("Could not allocate texture '" + label + "'");
    glBindTexture(target, image->id);
    for (unsigned i = 0; i < (cube ? 6u : 1u); ++i) {
        const GLenum face = cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + i : target;
        glTexImage2D(face, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, faces[i]);
    }
    glGenerateMipmap(target);
    GLint generatedWidth = 0;
    glGetTexLevelParameteriv(cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : target,
                             levels - 1, GL_TEXTURE_WIDTH, &generatedWidth);
    glBindTexture(target, static_cast<GLuint>(previous));
    if (generatedWidth != 1)
        throw std::runtime_error("Could not upload texture or generate mipmaps for '" + label + "'");
    return image;
}

void OpenGL::bindImage(Image& resource, unsigned unit, const TextureSampling& sampling)
{
    auto& image = static_cast<GlImage&>(resource);
    glBindTexture(image.target, image.id);
    glBindSampler(unit, image.sampler(sampling));
}
}
