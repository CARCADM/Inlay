#pragma once

#include "graphicsBackend.hpp"
#include <filesystem>

namespace backendSelection {
void project(const std::filesystem::path& directory);
GraphicsBackend active();
GraphicsBackend preferred();
void save(GraphicsBackend backend);
}
