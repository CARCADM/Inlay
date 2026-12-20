#include "sisl.hpp"

#include <stdexcept>
#include <string>

#ifdef _WIN32
#include <d3dcompiler.h>
#include <wrl/client.h>
#define SISL_GL_CALL __stdcall
#else
#define SISL_GL_CALL
#endif

namespace sisl {
namespace {

#ifdef _WIN32
Bytes compileBytecode(const std::string& source, const char* profile)
{
    Microsoft::WRL::ComPtr<ID3DBlob> code;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const auto result = D3DCompile(source.data(), source.size(), profile, nullptr, nullptr,
                                   "main", profile, D3DCOMPILE_OPTIMIZATION_LEVEL3 |
                                   D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (FAILED(result)) {
        const std::string message = errors
            ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize())
            : "D3DCompile failed";
        throw std::runtime_error(std::string(profile) + ": " + message);
    }
    const auto data = static_cast<const std::uint8_t*>(code->GetBufferPointer());
    return Bytes(data, data + code->GetBufferSize());
}
#endif

// Resolve only the functions SiSL uses, with no dependency on a particular GL loader.
template<typename Result, typename... Args>
auto load(GlResolver resolve, const char* name)
{
    auto proc = resolve(name);
    if (!proc) {
        throw std::runtime_error(std::string("missing OpenGL function ") + name);
    }
    return reinterpret_cast<Result (SISL_GL_CALL *)(Args...)>(proc);
}

struct GlObject {
    unsigned id;
    void (SISL_GL_CALL *destroy)(unsigned);

    ~GlObject()
    {
        if (id) {
            destroy(id);
        }
    }
};

constexpr unsigned vertexShader = 0x8B31;
constexpr unsigned fragmentShader = 0x8B30;
constexpr unsigned compileStatus = 0x8B81;
constexpr unsigned linkStatus = 0x8B82;
constexpr unsigned infoLogLength = 0x8B84;
constexpr unsigned retrievableHint = 0x8257;
constexpr unsigned binaryLength = 0x8741;

void checkStatus(GlResolver resolve, unsigned id, unsigned status, const char* label)
{
    const bool link = status == linkStatus;
    const auto query = load<void, unsigned, unsigned, int*>(
        resolve, link ? "glGetProgramiv" : "glGetShaderiv");
    int ok = 0;
    query(id, status, &ok);
    if (ok) {
        return;
    }
    int length = 0;
    query(id, infoLogLength, &length);
    std::string log;
    if (length > 0) {
        log.resize(length);
        load<void, unsigned, int, int*, char*>(resolve,
            link ? "glGetProgramInfoLog" : "glGetShaderInfoLog")(id, length, nullptr, log.data());
    }
    throw std::runtime_error(std::string(label) + " failed: " + log);
}

void attach(GlResolver resolve, unsigned program, unsigned stage, const std::string& source)
{
    const auto destroy = load<void, unsigned>(resolve, "glDeleteShader");
    GlObject shader{load<unsigned, unsigned>(resolve, "glCreateShader")(stage), destroy};
    if (!shader.id) {
        throw std::runtime_error("glCreateShader failed");
    }
    const auto text = source.c_str();
    load<void, unsigned, int, const char* const*, const int*>(resolve, "glShaderSource")(
        shader.id, 1, &text, nullptr);
    load<void, unsigned>(resolve, "glCompileShader")(shader.id);
    checkStatus(resolve, shader.id, compileStatus, stage == vertexShader ? "vertex" : "fragment");
    load<void, unsigned, unsigned>(resolve, "glAttachShader")(program, shader.id);
    // Deletion is deferred while the program holds an attachment.
}

} // namespace

Direct3DProgram compileDirect3D(const Program& program)
{
    if (program.target != Target::Hlsl) {
        throw std::invalid_argument("Direct3D compilation requires HLSL");
    }
#ifdef _WIN32
    return {compileBytecode(program.vertex.source, "vs_5_0"),
            compileBytecode(program.fragment.source, "ps_5_0")};
#else
    throw std::runtime_error("DXBC compilation requires the Windows SDK");
#endif
}

OpenGLProgram compileOpenGL(const Program& program, GlResolver resolve)
{
    if (!resolve || program.target == Target::Hlsl) {
        throw std::invalid_argument("OpenGL compilation requires GLSL and a function resolver");
    }
    const auto destroy = load<void, unsigned>(resolve, "glDeleteProgram");
    GlObject linked{load<unsigned>(resolve, "glCreateProgram")(), destroy};
    if (!linked.id) {
        throw std::runtime_error("glCreateProgram failed. Check the current OpenGL context");
    }
    attach(resolve, linked.id, vertexShader, program.vertex.source);
    attach(resolve, linked.id, fragmentShader, program.fragment.source);
    load<void, unsigned, unsigned, int>(resolve, "glProgramParameteri")(linked.id, retrievableHint, 1);
    load<void, unsigned>(resolve, "glLinkProgram")(linked.id);
    checkStatus(resolve, linked.id, linkStatus, "OpenGL link");

    int length = 0;
    load<void, unsigned, unsigned, int*>(resolve, "glGetProgramiv")(linked.id, binaryLength, &length);
    if (length <= 0) {
        throw std::runtime_error("driver returned no OpenGL program binary");
    }
    OpenGLProgram result{0, Bytes(static_cast<std::size_t>(length))};
    int written = 0;
    load<void, unsigned, int, int*, unsigned*, void*>(resolve, "glGetProgramBinary")(
        linked.id, length, &written, &result.format, result.bytes.data());
    if (written <= 0 || written > length) {
        throw std::runtime_error("glGetProgramBinary failed");
    }
    result.bytes.resize(written);
    return result;
}

} // namespace sisl
