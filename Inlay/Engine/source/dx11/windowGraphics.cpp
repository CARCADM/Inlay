#include "private/windowGraphics.hpp"
#include "private/dxContext.hpp"

#include <SDL3/SDL.h>
#include <unordered_map>
#include <memory>
#include <algorithm>

namespace {
using dx::ComPtr;
using dx::check;
ComPtr<ID3D11Device> gpu;
ComPtr<ID3D11DeviceContext> immediate;
ComPtr<IDXGIFactory> factory;
SDL_Window* current = nullptr;
bool vsync = true;

struct Display {
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11RenderTargetView> color;
    ComPtr<ID3D11DepthStencilView> depth;
    int width = 0;
    int height = 0;

    void resize(SDL_Window* window)
    {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        w = std::max(1, w);
        h = std::max(1, h);
        if (width == w && height == h && color && depth) return;
        if (color) immediate->OMSetRenderTargets(0, nullptr, nullptr);
        color.Reset();
        depth.Reset();
        check(chain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0), "resize display");
        ComPtr<ID3D11Texture2D> back;
        check(chain->GetBuffer(0, IID_PPV_ARGS(&back)), "get back buffer");
        check(gpu->CreateRenderTargetView(back.Get(), nullptr, &color), "create display view");
        D3D11_TEXTURE2D_DESC desc{};
        back->GetDesc(&desc);
        desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        ComPtr<ID3D11Texture2D> texture;
        check(gpu->CreateTexture2D(&desc, nullptr, &texture), "create display depth");
        check(gpu->CreateDepthStencilView(texture.Get(), nullptr, &depth), "create depth view");
        width = w;
        height = h;
    }
};
std::unordered_map<SDL_Window*, Display> displays;

void initialize()
{
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    for (auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        HRESULT result = D3D11CreateDevice(nullptr, driver, nullptr, 0, &level, 1,
                                           D3D11_SDK_VERSION, &gpu, nullptr, &immediate);
        if (SUCCEEDED(result)) break;
        if (driver == D3D_DRIVER_TYPE_WARP) check(result, "create feature level 11.0 device");
    }
    ComPtr<IDXGIDevice> device;
    ComPtr<IDXGIAdapter> adapter;
    check(gpu.As(&device), "query DXGI device");
    check(device->GetAdapter(&adapter), "get adapter");
    check(adapter->GetParent(IID_PPV_ARGS(&factory)), "get swap chain factory");
}
}

ID3D11Device* dx::device() noexcept { return gpu.Get(); }
ID3D11DeviceContext* dx::context() noexcept { return immediate.Get(); }

void dx::bindDisplay(bool resize)
{
    auto& display = displays.at(current);
    if (resize) display.resize(current);
    immediate->OMSetRenderTargets(1, display.color.GetAddressOf(), display.depth.Get());
}

namespace windowGraphics::dx11 {
SDL_Window* create(const char* title, int width, int height, SDL_WindowFlags flags)
{
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow(title, width, height, flags), SDL_DestroyWindow);
    if (!window) throw std::runtime_error(std::string("Window creation: ") + SDL_GetError());
    try {
        if (!gpu) initialize();
        auto handle = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window.get()),
                                                           SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = handle;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        Display display;
        check(factory->CreateSwapChain(gpu.Get(), &desc, &display.chain), "create swap chain");
        factory->MakeWindowAssociation(handle, DXGI_MWA_NO_ALT_ENTER);
        display.resize(window.get());
        displays.emplace(window.get(), std::move(display));
        current = window.get();
        return window.release();
    } catch (...) {
        if (displays.empty()) shutdown();
        throw;
    }
}

bool selected(SDL_Window* window) noexcept { return current == window; }

bool select(SDL_Window* window) noexcept
{
    if (!displays.count(window)) return false;
    current = window;
    return true;
}

void release(SDL_Window* window) noexcept
{
    displays.erase(window);
    if (current == window) current = nullptr;
}

void shutdown() noexcept
{
    if (immediate) immediate->ClearState();
    displays.clear();
    current = nullptr;
    factory.Reset();
    immediate.Reset();
    gpu.Reset();
    vsync = true;
}

void bindDisplay(bool resize) { dx::bindDisplay(resize); }

void viewport(int width, int height)
{
    D3D11_VIEWPORT view{0, 0, float(width), float(height), 0, 1};
    immediate->RSSetViewports(1, &view);
}

void clearFrame(const glm::vec4& color)
{
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    immediate->OMGetRenderTargets(1, &target, &depth);
    immediate->ClearRenderTargetView(target.Get(), &color.x);
    immediate->ClearDepthStencilView(depth.Get(), D3D11_CLEAR_DEPTH, 1, 0);
}

bool present(SDL_Window* window)
{
    check(displays.at(window).chain->Present(vsync ? 1 : 0, 0), "present");
    return true;
}

bool setVSync(bool enabled)
{
    vsync = enabled;
    return true;
}
}
