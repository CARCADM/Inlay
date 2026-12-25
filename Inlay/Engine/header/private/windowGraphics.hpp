#pragma once

#include <SDL3/SDL_video.h>
#include <glm/vec4.hpp>

// Engine owns the shared graphics session. The caller destroys each returned SDL window.
namespace windowGraphics {
SDL_Window* create(const char* title, int width, int height, SDL_WindowFlags flags);
bool selected(SDL_Window* window) noexcept;
bool select(SDL_Window* window) noexcept;
void release(SDL_Window* window) noexcept;
void shutdown() noexcept;
void bindDisplay(bool resize = true);
void viewport(int width, int height);
void clearFrame(const glm::vec4& color);
bool present(SDL_Window* window);
bool setVSync(bool enabled);
}

namespace windowGraphics::opengl {
SDL_Window* create(const char* title, int width, int height, SDL_WindowFlags flags);
bool selected(SDL_Window* window) noexcept;
bool select(SDL_Window* window) noexcept;
void release(SDL_Window* window) noexcept;
void shutdown() noexcept;
void bindDisplay(bool resize);
void viewport(int width, int height);
void clearFrame(const glm::vec4& color);
bool present(SDL_Window* window);
bool setVSync(bool enabled);
}
namespace windowGraphics::dx11 {
SDL_Window* create(const char* title, int width, int height, SDL_WindowFlags flags);
bool selected(SDL_Window* window) noexcept;
bool select(SDL_Window* window) noexcept;
void release(SDL_Window* window) noexcept;
void shutdown() noexcept;
void bindDisplay(bool resize);
void viewport(int width, int height);
void clearFrame(const glm::vec4& color);
bool present(SDL_Window* window);
bool setVSync(bool enabled);
}
