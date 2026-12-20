#include "private/shaderCache.hpp"

#include "assets.hpp"
#include "shader.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace {
bool enabled = true;

#ifdef _WIN32
using Digest = std::array<unsigned char, 32>;
constexpr int maxBinary = 64 * 1024 * 1024;

Digest digest(const void* bytes, std::size_t size)
{
    Digest result{};
    if (size > (std::numeric_limits<ULONG>::max)() ||
        BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                   static_cast<PUCHAR>(const_cast<void*>(bytes)), static_cast<ULONG>(size),
                   result.data(), static_cast<ULONG>(result.size())) < 0) {
        throw std::runtime_error("Shader cache hashing unavailable");
    }
    return result;
}

std::string hex(const Digest& value)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (auto byte : value) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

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

namespace fs = std::filesystem;
constexpr std::size_t maxAliases = 16 * 1024;
constexpr std::uintmax_t cacheBudget = 128 * 1024 * 1024;
constexpr std::size_t entryBudget = 256;
constexpr auto expiry = std::chrono::hours(24 * 30);
constexpr std::array<unsigned char, 8> signature{'S', 'H', 'D', 'R', 'G', 'L', 0, 2};

struct Header {
    Digest checksum;
    Digest fingerprint;
    std::array<unsigned char, 8> magic;
    GLenum format;
    std::uint32_t aliasBytes;
};
static_assert(sizeof(Header) == 80);

bool hexName(const std::string& name)
{
    return name.size() == 32 && name.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// Before version 2, entries had no magic. Verify the old checksum before retiring one.
bool legacyEntry(const fs::path& path, std::uintmax_t size)
{
    constexpr auto offset = 2 * sizeof(Digest);
    if (size <= offset + sizeof(GLenum) || size > offset + sizeof(GLenum) + maxBinary) {
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    Digest checksum{};
    input.read(reinterpret_cast<char*>(checksum.data()), checksum.size());
    input.seekg(offset);
    std::vector<unsigned char> payload(static_cast<std::size_t>(size - offset));
    return input.read(reinterpret_cast<char*>(payload.data()), payload.size()) &&
           digest(payload.data(), payload.size()) == checksum;
}

struct Entry {
    fs::path path;
    fs::file_time_type modified;
    std::uintmax_t size;
};

void prune(const fs::path& current)
{
    const auto cutoff = fs::file_time_type::clock::now() - expiry;
    std::vector<Entry> entries;
    std::uintmax_t bytes = 0;
    std::error_code error;
    for (const auto& file : fs::directory_iterator(current.parent_path())) {
        const auto& path = file.path();
        if ((path.extension() != ".bin" && path.extension() != ".sislc") ||
            !fs::is_regular_file(file.symlink_status(error))) {
            continue;
        }
        const auto name = path.stem().u8string();
        const auto size = file.file_size(error);
        if (error) {
            continue;
        }
        if (hexName(name) && legacyEntry(path, size)) {
            fs::remove(path, error);
            continue;
        }
        if (name.rfind("v2-", 0) != 0 || !hexName(name.substr(3))) {
            continue;
        }
        Header header{};
        std::ifstream input(path, std::ios::binary);
        input.read(reinterpret_cast<char*>(&header), sizeof(header));
        if (!input || header.magic != signature) {
            continue;
        }
        input.close();
        const auto modified = file.last_write_time(error);
        if (error) {
            continue;
        }
        if (path != current && modified < cutoff && fs::remove(path, error)) {
            continue;
        }
        entries.push_back({path, modified, size});
        bytes += size;
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.modified < b.modified;
    });
    auto count = entries.size();
    for (const auto& entry : entries) {
        if (count <= entryBudget && bytes <= cacheBudget) {
            break;
        }
        if (entry.path != current && fs::remove(entry.path, error)) {
            bytes -= entry.size;
            --count;
        }
    }
}

void maintain(const fs::path& current, bool published)
{
    // Only scan on the first access per project, daily thereafter, and after writes.
    static fs::path lastDirectory;
    static fs::file_time_type lastScan;
    const auto now = fs::file_time_type::clock::now();
    const auto day = std::chrono::hours(24);
    std::error_code error;
    if (!published && fs::last_write_time(current, error) < now - day && !error) {
        fs::last_write_time(current, now, error);
    }
    if (published || current.parent_path() != lastDirectory || now - lastScan >= day) {
        prune(current);
        lastDirectory = current.parent_path();
        lastScan = now;
    }
}

bool readAliases(std::string_view data, ShaderCache::Aliases& result)
{
    // Both names are generated from identifiers and cannot contain '=' or a newline.
    while (!data.empty()) {
        const auto end = data.find('\n');
        const auto split = data.find('=');
        if (end == data.npos || end < 3 || split == 0 || split >= end - 1) {
            return false;
        }
        if (!result.emplace(data.substr(0, split), data.substr(split + 1, end - split - 1)).second) {
            return false;
        }
        data.remove_prefix(end + 1);
    }
    return true;
}

// Keep the previous entry intact until a complete replacement is ready.
bool publish(const std::filesystem::path& destination, const std::vector<unsigned char>& data)
{
    std::filesystem::create_directories(destination.parent_path());
    const auto temp = destination.parent_path() /
        (std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()) + ".tmp");
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const bool complete = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr)
                          && written == data.size();
    const bool closed = CloseHandle(file) != 0;
    if (!complete || !closed || !MoveFileExW(temp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}
#endif
} // namespace

void Shader::setCacheEnabled(bool value)
{
    enabled = value;
}

bool Shader::cacheEnabled()
{
    return enabled;
}

ShaderCache::ShaderCache(const std::string& label, const std::string& vertex,
                         const std::string& fragment, const std::string& geometry,
                         const std::string& compute, bool sislSource)
{
#ifdef _WIN32
    if (!enabled || !glProgramBinary || !glGetProgramBinary || !glProgramParameteri) {
        return;
    }
    GLint formats = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    if (formats <= 0) {
        return;
    }
    try {
        std::string stages;
        for (const auto* source : {&vertex, &fragment, &geometry, &compute}) {
            stages += hex(digest(source->data(), source->size()));
        }
        // One stable slot per asset. Bump the SiSL revision when lowering or mappings change.
        const auto asset = fs::u8path(label).lexically_normal().generic_u8string();
        const auto key = hex(digest(asset.data(), asset.size()));
        const auto identity = key + stages + (sislSource ? "sisl430-v2" : "glsl") + driverIdentity();
        fingerprint_ = digest(identity.data(), identity.size());
        auto root = Assets::root().lexically_normal();
        if (root.filename().empty()) {
            root = root.parent_path();
        }
        const auto directory = root.parent_path() / ".shader-cache";
        const auto attributes = GetFileAttributesW(directory.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            return;
        }
        // The complete key is checked in the header. Keep packaged Windows paths short.
        path_ = directory / ("v2-" + key.substr(0, 32) + (sislSource ? ".sislc" : ".bin"));
    } catch (const std::exception&) {
        // Caching is optional even when filesystem or driver identification fails.
    }
#endif
}

bool ShaderCache::restore(GLuint program, Aliases& aliases) const
{
#ifdef _WIN32
    if (path_.empty()) {
        return false;
    }
    glProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    try {
        std::ifstream input(path_, std::ios::binary | std::ios::ate);
        const auto length = input.tellg();
        if (length <= std::streamoff(sizeof(Header)) ||
            length > std::streamoff(sizeof(Header) + maxAliases + maxBinary)) {
            return false;
        }
        input.seekg(0);
        Header header{};
        input.read(reinterpret_cast<char*>(&header), sizeof(header));
        if (!input || header.magic != signature || header.fingerprint != fingerprint_ ||
            header.aliasBytes > maxAliases) {
            return false;
        }
        const auto offset = sizeof(Header) + header.aliasBytes;
        if (length <= std::streamoff(offset) || length > std::streamoff(offset + maxBinary)) {
            return false;
        }
        std::vector<unsigned char> data(static_cast<std::size_t>(length));
        input.seekg(0);
        if (!input.read(reinterpret_cast<char*>(data.data()), data.size()) ||
            digest(data.data() + sizeof(Digest), data.size() - sizeof(Digest)) != header.checksum) {
            return false;
        }
        input.close();
        Aliases restored;
        const auto names = reinterpret_cast<const char*>(data.data() + sizeof(Header));
        if (!readAliases({names, header.aliasBytes}, restored)) {
            return false;
        }
        GLint count = 0;
        glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &count);
        std::vector<GLint> formats(count);
        glGetIntegerv(GL_PROGRAM_BINARY_FORMATS, formats.data());
        if (std::find(formats.begin(), formats.end(), static_cast<GLint>(header.format)) == formats.end()) {
            return false;
        }
        glProgramBinary(program, header.format, data.data() + offset,
                        static_cast<GLsizei>(data.size() - offset));
        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE) {
            return false;
        }
        aliases.swap(restored);
    } catch (const std::exception&) {
        return false;
    }
    try {
        maintain(path_, false);
    } catch (const std::exception&) {
        // Cleanup failures do not invalidate a program already accepted by the driver.
    }
    return true;
#else
    return false;
#endif
}

void ShaderCache::save(GLuint program, const Aliases& aliases) const
{
#ifdef _WIN32
    if (path_.empty()) {
        return;
    }
    try {
        GLint length = 0;
        glGetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
        if (length <= 0 || length > maxBinary) {
            return;
        }
        std::string names;
        for (const auto& [generated, engine] : aliases) {
            names += generated + "=" + engine + "\n";
        }
        if (names.size() > maxAliases) {
            return;
        }
        Header header{{}, fingerprint_, signature, 0, static_cast<std::uint32_t>(names.size())};
        const auto offset = sizeof(Header) + names.size();
        std::vector<unsigned char> data(offset + length);
        GLsizei written = 0;
        glGetProgramBinary(program, length, &written, &header.format, data.data() + offset);
        if (written <= 0 || written > length) {
            return;
        }
        data.resize(offset + written);
        std::memcpy(data.data(), &header, sizeof(header));
        std::copy(names.begin(), names.end(), data.begin() + sizeof(header));
        const auto checksum = digest(data.data() + sizeof(Digest), data.size() - sizeof(Digest));
        std::copy(checksum.begin(), checksum.end(), data.begin());
        if (publish(path_, data)) {
            maintain(path_, true);
        }
    } catch (const std::exception&) {
        // A read-only or full cache must not prevent use of the linked program.
    }
#endif
}
