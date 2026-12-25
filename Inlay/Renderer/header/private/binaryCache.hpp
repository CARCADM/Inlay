#pragma once

#include <cstdint>
#include <vector>
#include <array>
#include <filesystem>
#include <string>
#include <unordered_map>

/// Optional local program binary for a specific set of stage sources and driver.
class BinaryCache {
public:
    using Aliases = std::unordered_map<std::string, std::string>;
    BinaryCache(const std::string& label, const std::string& vertex, const std::string& fragment,
                const std::string& geometry, const std::string& compute, bool sislSource,
                const std::string& target);
    using Bytes = std::vector<unsigned char>;
    static void setEnabled(bool value);
    static bool enabled();
    bool restore(Bytes& bytes, std::uint32_t& format, Aliases& aliases) const;
    void save(const Bytes& bytes, std::uint32_t format, const Aliases& aliases) const;

private:
    inline static bool enabled_ = true;
    std::filesystem::path path_;
    std::array<unsigned char, 32> fingerprint_{};
};
