#include "sisl.hpp"

#include "parser.hpp"
#include "semantic.hpp"
#include "private/checkedStage.hpp"

#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace sisl {
namespace {

std::string readSource(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error(path.u8string() + ": cannot open SiSL source");
    }
    std::ostringstream contents;
    contents << input.rdbuf();
    if (contents.bad() || input.bad()) {
        throw std::runtime_error(path.u8string() + ": error reading SiSL source");
    }
    return contents.str();
}

detail::CheckedStage parseStage(std::string_view source, const std::string& label)
{
    try {
        return detail::CheckedStage(parse(source));
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(label + ":" + error.what());
    }
}

Program compilePair(std::string_view first, std::string_view second, Target target,
                    std::string firstName, std::string secondName)
{
    auto vertex = parseStage(first, firstName);
    auto fragment = parseStage(second, secondName);
    validateInterfaces(vertex.shader, firstName, fragment.shader, secondName);
    if (vertex.shader.stage == Stage::Fragment) {
        std::swap(vertex, fragment);
        std::swap(firstName, secondName);
    }
    const std::string* current = &firstName;
    try {
        auto vs = detail::emitStage(vertex, target);
        current = &secondName;
        return {target, std::move(vs), detail::emitStage(fragment, target, &vertex.shader)};
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(*current + ":" + error.what());
    }
}

} // namespace

Program compile(std::string_view first, std::string_view second, Target target)
{
    return compilePair(first, second, target, "first", "second");
}

Program compileFiles(const std::filesystem::path& first, const std::filesystem::path& second,
                     Target target)
{
    return compilePair(readSource(first), readSource(second), target, first.u8string(), second.u8string());
}

void writeBinary(const std::filesystem::path& path, const Bytes& bytes)
{
    if (bytes.empty()) {
        throw std::invalid_argument("cannot write empty shader bytecode");
    }
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output) {
        throw std::runtime_error(path.u8string() + ": cannot write shader bytecode");
    }
}

void writeOpenGLCache(const std::filesystem::path& path, const OpenGLProgram& program)
{
    if (program.bytes.empty() || program.bytes.size() > std::numeric_limits<int>::max()) {
        throw std::invalid_argument("invalid OpenGL binary size");
    }
    const auto length = static_cast<std::uint32_t>(program.bytes.size());
    const std::uint32_t header[] = {0x314C5353, program.format, length};
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(header), sizeof(header));
    output.write(reinterpret_cast<const char*>(program.bytes.data()), length);
    output.close();
    if (!output) {
        throw std::runtime_error(path.u8string() + ": cannot write OpenGL cache");
    }
}

OpenGLProgram readOpenGLCache(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    input.seekg(0);
    std::uint32_t header[3]{};
    input.read(reinterpret_cast<char*>(header), sizeof(header));
    const auto length = header[2];
    if (!input || header[0] != 0x314C5353 || !length ||
        length > std::numeric_limits<int>::max() || size != std::streamoff(sizeof(header) + length)) {
        throw std::runtime_error(path.u8string() + ": missing or invalid OpenGL cache");
    }
    OpenGLProgram result{header[1], Bytes(length)};
    if (!input.read(reinterpret_cast<char*>(result.bytes.data()), length)) {
        throw std::runtime_error(path.u8string() + ": cannot read OpenGL cache");
    }
    return result;
}

} // namespace sisl
