#pragma once

#include "private/backend.hpp"
#include "private/dxContext.hpp"

#include <string>
#include <unordered_map>

namespace dx {
enum class Stage { Vertex, Pixel, Geometry };

// Values are written at the compiler-reflected byte offsets of b0.
struct Constants {
    struct Field {
        UINT offset, bytes;
    };
    std::unordered_map<std::string, Field> fields;
    std::unordered_map<std::string, UINT> resources;
    ComPtr<ID3D11Buffer> buffer;
    std::vector<unsigned char> data;
};

struct Program final : graphics::Program {
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11GeometryShader> geometry;
    ComPtr<ID3D11ComputeShader> compute;
    ComPtr<ID3D11InputLayout> layout;
    mutable Constants stages[3];
    int legacyLimit = 0;
    bool cached = false;

    bool uses(const char* name) const;
    void write(const char* name, const void* data, std::size_t bytes) const;
    template<class T> void set(const char* name, const T& value) const
    {
        write(name, &value, sizeof(value));
    }
    void set(const char* name, bool value) const { set(name, int(value)); }
    void bind() const;
};

ComPtr<ID3D11Buffer> buffer(UINT flags, std::size_t bytes, const void* data = nullptr, UINT stride = 0);
ComPtr<ID3D11ComputeShader> computeShader(const std::string& source, const std::string& label);
void readBuffer(ID3D11Buffer* source, void* output, UINT bytes);
void bindResource(Stage stage, UINT slot, ID3D11ShaderResourceView* view, ID3D11SamplerState* sampler);
void clearResources();
}
