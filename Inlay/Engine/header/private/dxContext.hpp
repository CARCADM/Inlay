#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <wrl/client.h>
#include <stdexcept>
#include <string>

namespace dx {
using Microsoft::WRL::ComPtr;

// Borrowed from Engine until the last window closes.
ID3D11Device* device() noexcept;
ID3D11DeviceContext* context() noexcept;
void bindDisplay(bool resize = true);

inline void check(HRESULT result, const std::string& operation)
{
    if (FAILED(result))
        throw std::runtime_error("DX11 " + operation + " failed (HRESULT " + std::to_string(result) + ")");
}
}
