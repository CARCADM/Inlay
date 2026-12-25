#include "private/backendSelection.hpp"

#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>

namespace backendSelection {
namespace {
namespace fs = std::filesystem;
fs::path directory;

const fs::path& settingsFile()
{
    static const auto file = (directory.empty() ? fs::current_path() : directory) / "inlay.renderer";
    return file;
}
}

void project(const fs::path& root)
{
    directory = root;
}

GraphicsBackend preferred()
{
    const auto& file = settingsFile();
    std::ifstream input(file, std::ios::binary);
    if (!input) {
        if (!fs::exists(file)) return GraphicsBackend::OpenGL;
        throw std::runtime_error("Cannot read " + file.u8string());
    }
    // Match the Hub's bounded, whitespace-tolerant ASCII settings reader.
    char bytes[128];
    input.read(bytes, sizeof(bytes));
    if (input.bad()) throw std::runtime_error("Cannot read " + file.u8string());
    if (input.eof()) {
        std::string name(bytes, static_cast<std::size_t>(input.gcount()));
        constexpr auto whitespace = " \t\r\n\v\f";
        name.erase(0, name.find_first_not_of(whitespace));
        if (!name.empty()) name.erase(name.find_last_not_of(whitespace) + 1);
        if (name == "DX11") return GraphicsBackend::DX11;
        if (name == "OpenGL") return GraphicsBackend::OpenGL;
    }
    throw std::invalid_argument("Expected OpenGL or DX11 in " + file.u8string());
}

GraphicsBackend active()
{
    static const auto selected = preferred();
    return selected;
}

void save(GraphicsBackend backend)
{
    if (backend != GraphicsBackend::OpenGL && backend != GraphicsBackend::DX11)
        throw std::invalid_argument("Unknown graphics backend");
    // Freeze this launch even if a script requests a change before creating a window.
    (void)active();
    const auto& file = settingsFile();
    // A crashed writer must not block later saves. Publish only a complete file.
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto scratch = file.parent_path() / (".inlay-renderer-" + std::to_string(stamp));
    if (!fs::create_directory(scratch))
        throw std::runtime_error("Cannot reserve renderer settings file in " + file.parent_path().u8string());
    const auto temp = scratch / "pending";
    try {
        std::ofstream output(temp);
        output << (backend == GraphicsBackend::DX11 ? "DX11\n" : "OpenGL\n");
        output.close();
        if (!output) throw std::runtime_error("Cannot save " + file.u8string());
        fs::rename(temp, file);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        fs::remove(scratch, ignored);
        throw;
    }
    std::error_code ignored;
    fs::remove(scratch, ignored);
}
}
