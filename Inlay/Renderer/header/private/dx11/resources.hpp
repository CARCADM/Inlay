#pragma once

#include "private/dx11/program.hpp"
#include "texture.hpp"

namespace dx {
struct Lights final : graphics::LightBuffer {
    UINT count = 0;
    ComPtr<ID3D11Buffer> records;
    ComPtr<ID3D11ShaderResourceView> view;
};

struct Storage {
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11UnorderedAccessView> view;
};
Storage storage(UINT count, const void* data = nullptr);
void bindState(GraphicsSettings settings, bool transparent = false);
GraphicsSettings& settings();
ID3D11SamplerState* sampler(const TextureSampling& sampling);
void drawGeometry(const graphics::MeshDraw& draw);
}
