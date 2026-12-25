#include "private/windowGraphics.hpp"
#include "private/backendSelection.hpp"

namespace windowGraphics {
SDL_Window* create(const char* title, int width, int height, SDL_WindowFlags flags)
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::create(title, width, height, flags);
    return opengl::create(title, width, height, flags);
}

bool selected(SDL_Window* window) noexcept
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::selected(window);
    return opengl::selected(window);
}

bool select(SDL_Window* window) noexcept
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::select(window);
    return opengl::select(window);
}

void release(SDL_Window* window) noexcept
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::release(window);
    return opengl::release(window);
}

void shutdown() noexcept
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::shutdown();
    return opengl::shutdown();
}

void bindDisplay(bool resize)
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::bindDisplay(resize);
    return opengl::bindDisplay(resize);
}

void viewport(int width, int height)
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::viewport(width, height);
    return opengl::viewport(width, height);
}

void clearFrame(const glm::vec4& color)
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::clearFrame(color);
    return opengl::clearFrame(color);
}

bool present(SDL_Window* window)
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::present(window);
    return opengl::present(window);
}

bool setVSync(bool enabled)
{
    if (backendSelection::active() == GraphicsBackend::DX11)
        return dx11::setVSync(enabled);
    return opengl::setVSync(enabled);
}
}
