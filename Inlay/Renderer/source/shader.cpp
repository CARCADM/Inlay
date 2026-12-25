#include "shader.hpp"
#include "assets.hpp"
#include "core.hpp"
#include "builtinShaders.hpp"
#include "private/shaderState.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace {
std::string readSislStage(const std::string& filename)
{
    std::ifstream input(Assets::resolve(filename), std::ios::binary);
    if (!input) {
        throw std::runtime_error(filename + ": cannot open SiSL stage");
    }
    std::ostringstream source;
    source << input.rdbuf();
    if (input.bad() || source.bad()) {
        throw std::runtime_error(filename + ": cannot read SiSL stage");
    }
    return source.str();
}
}

Shader Shader::load(const std::string& filename)
{
    return ShaderCompiler{}.registerShader(filename);
}

void Shader::reload()
{
    if (!state_ || state_->filename.empty())
        throw std::logic_error("Only file-backed shaders can be reloaded");
    auto replacement = load(state_->filename);
    if (replacement.isCompute() != isCompute())
        throw std::invalid_argument(state_->filename + ": cannot switch between graphics and compute on reload");

    // All copies share this state. Swap only after a successful, compatible link.
    std::swap(*state_, *replacement.state_);
}

void Shader::setCacheEnabled(bool enabled)
{
    graphics::device().setCacheEnabled(enabled);
}

bool Shader::cacheEnabled()
{
    return graphics::device().cacheEnabled();
}

bool Shader::loadedFromCache() const noexcept
{
    return state_ && graphics::device().loadedFromCache(*state_->program);
}

bool Shader::isCompute() const noexcept
{
    return state_ && state_->compute;
}

bool Shader::hasGeometry() const noexcept
{
    return state_ && state_->geometry;
}

std::vector<float> Shader::dispatch(const std::vector<float>& data, unsigned groupsX,
                                    unsigned groupsY, unsigned groupsZ) const
{
    if (!isCompute()) throw std::logic_error("Shader dispatch requires a compute program");
    return graphics::device().dispatch(*state_->program, data, groupsX, groupsY, groupsZ);
}

Shader ShaderCompiler::compile(const std::string& vertex, const std::string& fragment,
                               const std::string& label, const std::string& geometry,
                               const std::string& compute, bool sislSource)
{
    auto state = std::make_shared<Shader::State>();
    state->program = graphics::device().compile(vertex, fragment, label, geometry, compute, sislSource);
    state->geometry = !geometry.empty();
    state->compute = !compute.empty();
    return Shader(std::move(state));
}

Shader ShaderCompiler::shadowDepth()
{
    return compile(builtinShaders::unlitVertex, builtinShaders::shadowFragment,
                   "Scene shadow depth shader", {}, {}, true);
}

Shader ShaderCompiler::builtin2D()
{
    static std::weak_ptr<Shader::State> cached;
    if (auto state = cached.lock()) return Shader(state);
    auto shader = compile(builtinShaders::unlitVertex, builtinShaders::unlitFragment,
                          "Built-in 2D shader", {}, {}, true);
    cached = shader.state_;
    return shader;
}

Shader ShaderCompiler::builtin3D()
{
    static std::weak_ptr<Shader::State> cached;
    if (auto state = cached.lock()) return Shader(state);
    auto shader = compile(builtinShaders::litVertex, builtinShaders::litFragment,
                          "Built-in 3D shader", {}, {}, true);
    cached = shader.state_;
    return shader;
}

Shader ShaderCompiler::reloadShader(const std::string& filename)
{
    const auto found = shaders_.find(Assets::resolve(filename).u8string());
    if (found == shaders_.end()) return registerShader(filename);
    found->second.reload();
    return found->second;
}

Shader ShaderCompiler::registerShader(const std::string& filename)
{
    const auto path = Assets::resolve(filename);
    const auto extension = path.extension();
    if (extension != ENGINE_SHADER_EXTENSION && extension != LEGACY_SHADER_EXTENSION && extension != ".sisl")
        throw std::invalid_argument("Expected a " ENGINE_SHADER_EXTENSION " shader or .sisl pair: " + filename);
    const auto key = path.u8string();
    const auto cached = shaders_.find(key);
    if (cached != shaders_.end()) return cached->second;
    if (extension == ".sisl") {
        const auto stem = filename.substr(0, filename.size() - 5);
        const auto vertex = readSislStage(stem + ".vert.sisl");
        const auto fragment = readSislStage(stem + ".frag.sisl");
        auto shader = compile(vertex, fragment, filename, {}, {}, true);
        shader.state_->filename = filename;
        shaders_.emplace(key, shader);
        return shader;
    }
    auto nativePath = path;
    if (Core::backend() == GraphicsBackend::DX11) {
        const auto companion = path.stem().u8string() + ".dx11" + extension.u8string();
        const auto candidate = path.parent_path() / std::filesystem::u8path(companion);
        if (std::filesystem::is_regular_file(candidate))
            nativePath = Assets::resolve(candidate.lexically_relative(std::filesystem::weakly_canonical(
                Assets::root())).generic_u8string());
    }
    std::ifstream file(nativePath, std::ios::binary);
    if (!file) throw std::runtime_error("Shader '" + filename + "' could not be opened at " + path.u8string());
    constexpr std::array<const char*, 4> names{"vertex", "fragment", "geometry", "compute"};
    std::array<std::string, 4> sources;
    std::array<bool, 4> seen{}, content{};
    int section = -1;
    std::size_t lineNumber = 0;
    std::string line;
    while (std::getline(file, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        auto start = line.find_first_not_of(" \t\r");
        auto end = line.find_last_not_of(" \t\r");
        const std::string trimmed = start == std::string::npos ? "" : line.substr(start, end - start + 1);
        auto fail = [&](const std::string& reason) {
            throw std::runtime_error("Shader '" + filename + "', line " + std::to_string(lineNumber) + ": " +
                                     reason);
        };
        if (line.find('\0') != std::string::npos) fail("shader source contains a null byte");
        if (trimmed.rfind("#stage", 0) == 0) {
            auto stage = std::find_if(names.begin(), names.end(), [&](const char* name) {
                return trimmed == std::string("#stage ") + name;
            });
            if (stage == names.end()) fail("expected #stage vertex, fragment, geometry or compute");
            section = static_cast<int>(stage - names.begin());
            if (seen[section]) fail("duplicate " + std::string(*stage) + " section");
            if (seen[3] || (section == 3 && (seen[0] || seen[1] || seen[2])))
                fail("compute must be the only stage in its file");
            seen[section] = true;
            sources[section] = std::string(lineNumber, '\n'); // Preserve original source line numbers.
        }
        else if (section < 0) {
            if (!trimmed.empty() && trimmed.rfind("//", 0) != 0)
                fail("Shader content must appear inside a stage section");
        }
        else {
            sources[section] += line + '\n';
            if (!trimmed.empty() && trimmed.rfind("//", 0) != 0) content[section] = true;
        }
    }
    if (file.bad()) throw std::runtime_error("Shader '" + filename + "': file read failed");
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (!seen[i] && !seen[3] && i < 2)
            throw std::runtime_error("Shader '" + filename + "': missing " + names[i] + " section");
        if (seen[i] && !content[i])
            throw std::runtime_error("Shader '" + filename + "': empty " + names[i] + " section");
    }
    auto shader = compile(sources[0], sources[1], filename, sources[2], sources[3]);
    shader.state_->filename = filename;
    shaders_.emplace(key, shader);
    return shader;
}
