#pragma once

#include <glad/gl.h>
#include <array>
#include <filesystem>
#include <string>
#include <unordered_map>

/// Optional local program binary for a specific set of stage sources and driver.
class ShaderCache {
public:
    using Aliases = std::unordered_map<std::string, std::string>;
    ShaderCache(const std::string& label, const std::string& vertex, const std::string& fragment,
                const std::string& geometry, const std::string& compute, bool sislSource);
    /// Only publish restored binding names once the driver accepts the binary.
    bool restore(GLuint program, Aliases& aliases) const;
    void save(GLuint program, const Aliases& aliases) const;

private:
    std::filesystem::path path_;
    std::array<unsigned char, 32> fingerprint_{};
};
