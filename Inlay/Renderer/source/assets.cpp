#include "assets.hpp"
#include "private/backendSelection.hpp"

#include <algorithm>
#include <stdexcept>

namespace {
std::filesystem::path assetRoot;
}

void Assets::setRoot(const std::filesystem::path& directory)
{
    assetRoot = std::filesystem::absolute(directory).lexically_normal();
    auto root = assetRoot;
    if (root.filename().empty()) root = root.parent_path();
    backendSelection::project(root.parent_path());
}

std::filesystem::path Assets::root()
{
    return assetRoot.empty() ? std::filesystem::current_path() / "assets" : assetRoot;
}

std::filesystem::path Assets::resolve(const std::string& path)
{
    namespace fs = std::filesystem;
    std::string normalized = path;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    const auto relative = fs::u8path(normalized);
    if (relative.empty() || relative.has_root_path() || path.find(':') != std::string::npos ||
        path.find('\0') != std::string::npos)
        throw std::invalid_argument("Expected an asset-relative path: " + path);

    const auto base = fs::weakly_canonical(root());
    const auto file = fs::weakly_canonical(base / relative);
    const auto local = file.lexically_relative(base);
    if (local.empty() || local == "." || *local.begin() == "..")
        throw std::invalid_argument("Path escapes the asset directory: " + path);
    return file;
}
