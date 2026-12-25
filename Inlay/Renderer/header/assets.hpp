#pragma once

#include "engine_export.hpp"

#include <filesystem>
#include <string>

/** @brief Select the directory containing application assets. */
class Assets {
public:
    /** @brief Set the root for subsequent loads. Relative paths use the working directory.
     *  Call before the first graphics operation to locate inlay.renderer beside this folder.
     *  Later asset changes leave the project settings path and active backend unchanged. */
    static ENGINE_API void setRoot(const std::filesystem::path& directory);
    /** @brief Get the configured root. Defaults to assets/ in the working directory until explicitly set. */
    static ENGINE_API std::filesystem::path root();
    /** @brief Resolve a relative UTF-8 asset path. Throws if it escapes the configured directory. */
    static ENGINE_API std::filesystem::path resolve(const std::string& path);
};
