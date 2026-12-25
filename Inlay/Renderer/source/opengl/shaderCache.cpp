#include "private/opengl/shaderCache.hpp"
#include "private/opengl/device.hpp"

#include <algorithm>
#include <vector>
#include <stdexcept>
#include <windows.h>

namespace {
std::string driverIdentity()
{
    std::string identity = "EngineGL1";
    for (GLenum field : {GL_VENDOR, GL_RENDERER, GL_VERSION, GL_SHADING_LANGUAGE_VERSION}) {
        const auto* value = glGetString(field);
        if (!value) {
            throw std::runtime_error("Missing driver information");
        }
        identity += '\n';
        identity += reinterpret_cast<const char*>(value);
    }
    // Also detect updates when the driver keeps the same advertised GL version.
    HMODULE module = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(glad_glCreateShader), &module)) {
        wchar_t path[1024]{};
        const auto length = GetModuleFileNameW(module, path, 1024);
        if (length && length < 1024) {
            identity += '\n' + std::to_string(std::filesystem::last_write_time(path).time_since_epoch().count());
        }
    }
    return identity;
}

std::string targetIdentity(bool sisl)
{
    if (!BinaryCache::enabled() || !glProgramBinary || !glGetProgramBinary || !glProgramParameteri)
        return {};
    GLint formats = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    if (!formats) return {};
    try {
        return (sisl ? "sisl430-v3" : "glsl") + driverIdentity();
    } catch (const std::exception&) {
        return {};
    }
}
}

void graphics::OpenGL::setCacheEnabled(bool value)
{
    BinaryCache::setEnabled(value);
}

bool graphics::OpenGL::cacheEnabled()
{
    return BinaryCache::enabled();
}

ShaderCache::ShaderCache(const std::string& label, const std::string& vertex,
                         const std::string& fragment, const std::string& geometry,
                         const std::string& compute, bool sislSource)
    : cache_(label, vertex, fragment, geometry, compute, sislSource, targetIdentity(sislSource))
{
}

bool ShaderCache::restore(GLuint program, Aliases& aliases) const
{
    if (!BinaryCache::enabled() || !glProgramParameteri) return false;
    glProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    BinaryCache::Bytes bytes;
    GLuint format = 0;
    Aliases restored;
    if (!cache_.restore(bytes, format, restored)) return false;
    GLint count = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &count);
    std::vector<GLint> formats(count);
    glGetIntegerv(GL_PROGRAM_BINARY_FORMATS, formats.data());
    if (std::find(formats.begin(), formats.end(), static_cast<GLint>(format)) == formats.end())
        return false;
    glProgramBinary(program, format, bytes.data(), static_cast<GLsizei>(bytes.size()));
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) return false;
    aliases.swap(restored);
    return true;
}

void ShaderCache::save(GLuint program, const Aliases& aliases) const
{
    if (!BinaryCache::enabled() || !glGetProgramBinary) return;
    GLint length = 0;
    glGetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
    if (length <= 0 || length > 64 * 1024 * 1024) return;
    BinaryCache::Bytes data(length);
    GLsizei written = 0;
    GLuint format = 0;
    glGetProgramBinary(program, length, &written, &format, data.data());
    if (written <= 0 || written > length) return;
    data.resize(written);
    cache_.save(data, format, aliases);
}
