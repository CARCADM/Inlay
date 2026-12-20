#pragma once

#include "codegen.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace sisl {

enum class BindingKind { Attribute, Uniform, Texture, Sampler, CombinedSampler, Color, Storage };

/// One storage record member, in source order and with its SiSL type spelling.
struct StorageField {
    std::string name;
    std::string type;
};

/// Source-to-target mapping. Slot is a location, texture unit or register index.
/// For numeric uniforms use the generated name for lookup or constant-buffer reflection.
/// Combined OpenGL bindings identify both SiSL resources through name and sampler.
struct Binding {
    BindingKind kind;
    std::string name;
    std::string generatedName;
    unsigned slot;
    std::string sampler;
    /// Storage stride in bytes (zero for other bindings).
    unsigned stride = 0;
    /// Source image type for Texture and CombinedSampler bindings.
    std::string imageType;
    /// GLSL storage block identifier, distinct from the array variable name.
    std::string blockName;
    /// Empty for scalar/vector/matrix buffers and non-storage bindings.
    std::vector<StorageField> storageFields;
    /// Fixed-size uniform array length, zero for non-array values.
    unsigned extent = 0;
};

/// Owned source ready for native compilation, plus the stage's declared bindings.
struct StageSource {
    std::string source;
    std::vector<Binding> bindings;
};

/// As generate(), including binding metadata. Pass the paired vertex for fragment generation.
StageSource generateStage(const Shader& shader, Target target, const Shader* vertex = nullptr);

/// A validated vertex and fragment pair with entry point main in both stages.
struct Program {
    Target target;
    StageSource vertex;
    StageSource fragment;
};

/// Compile SiSL strings or files in either order. All results own their storage.
/// Throws std::runtime_error on I/O or shader errors. No graphics context is required.
Program compile(std::string_view first, std::string_view second, Target target = Target::Glsl430);
Program compileFiles(const std::filesystem::path& first, const std::filesystem::path& second,
                     Target target = Target::Glsl430);

using Bytes = std::vector<std::uint8_t>;

/// Optimized Shader Model 5 bytecode for CreateVertexShader and CreatePixelShader.
struct Direct3DProgram {
    Bytes vertex;
    Bytes pixel;
};

/// Compile HLSL through the Windows SDK. Throws on unsupported platforms or compiler errors.
Direct3DProgram compileDirect3D(const Program& program);

/// Driver-specific linked binary for glProgramBinary. Keep the format with the bytes.
/// Recompile from SiSL if the consuming driver rejects a cached program.
struct OpenGLProgram {
    unsigned format;
    Bytes bytes;
};

/// The host supplies its current context's function lookup for the duration of compilation.
using GlProc = void (*)();
using GlResolver = GlProc (*)(const char* name);

/// Compile and link GLSL on the current context's thread. Requires program binary support.
/// Throws on missing functions, compile/link errors or unavailable binary data.
OpenGLProgram compileOpenGL(const Program& program, GlResolver resolve);

/// Write a raw bytecode blob. Throws on empty data or a failed write.
void writeBinary(const std::filesystem::path& path, const Bytes& bytes);

/// Persist a driver-specific program with its format (conventional suffix .sislc).
/// Read only trusted local caches. The host stores extra metadata in its own container.
/// I/O errors and malformed headers throw std::runtime_error.
void writeOpenGLCache(const std::filesystem::path& path, const OpenGLProgram& program);
OpenGLProgram readOpenGLCache(const std::filesystem::path& path);

} // namespace sisl
