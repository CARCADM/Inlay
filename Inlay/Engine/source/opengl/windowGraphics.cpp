#include "private/windowGraphics.hpp"

#include <SDL3/SDL_error.h>
#include <glad/gl.h>
#include <stdexcept>
#include <string>

namespace windowGraphics::opengl {
namespace {
SDL_GLContext context = nullptr;

void require(bool success, const char* operation)
{
    if (!success) throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
}
}

SDL_Window* create(const char* title, int width, int height, SDL_WindowFlags flags)
{
    const bool first = !context;
    SDL_Window* window = nullptr;
    SDL_Window* previousWindow = SDL_GL_GetCurrentWindow();
    SDL_GLContext previousContext = SDL_GL_GetCurrentContext();
    try {
        // Identical pixel format/context attributes make our windows compatible.
        require(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4), "GL major version");
        require(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3), "GL minor version");
        require(SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE), "GL profile");
        require(SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1), "GL double buffering");
        require(SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24), "GL depth buffer");
        window = SDL_CreateWindow(title, width, height, flags | SDL_WINDOW_OPENGL);
        require(window != nullptr, "Window creation");
        if (first) {
            context = SDL_GL_CreateContext(window);
            require(context != nullptr, "OpenGL 4.3 core context creation");
        }
        require(SDL_GL_MakeCurrent(window, context), "Selecting window");
        if (first) {
            if (!gladLoadGL(reinterpret_cast<GLADloadfunc>(SDL_GL_GetProcAddress)) || !GLAD_GL_VERSION_4_3)
                throw std::runtime_error("Could not load OpenGL 4.3");
            // The new context already has the other engine defaults.
            glEnable(GL_DEPTH_TEST);
        }
        // Unsupported vsync is harmless; retain the driver's available mode.
        SDL_GL_SetSwapInterval(1);
        return window;
    } catch (...) {
        if (first) shutdown();
        if (previousContext) SDL_GL_MakeCurrent(previousWindow, previousContext);
        if (window) SDL_DestroyWindow(window);
        throw;
    }
}

bool selected(SDL_Window* window) noexcept
{
    return SDL_GL_GetCurrentWindow() == window && SDL_GL_GetCurrentContext() == context;
}

bool select(SDL_Window* window) noexcept
{
    return selected(window) || SDL_GL_MakeCurrent(window, context);
}

void release(SDL_Window*) noexcept {}

void shutdown() noexcept
{
    if (context) SDL_GL_DestroyContext(context);
    context = nullptr;
}

void bindDisplay(bool)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void viewport(int width, int height)
{
    glViewport(0, 0, width, height);
}

void clearFrame(const glm::vec4& color)
{
    // The depth mask also affects clears. Restore it before drawing.
    GLboolean depthWrite = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    if (!depthWrite) glDepthMask(GL_TRUE);
    glClearColor(color.r, color.g, color.b, color.a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!depthWrite) glDepthMask(GL_FALSE);
}

bool present(SDL_Window* window)
{
    return SDL_GL_SwapWindow(window);
}

bool setVSync(bool enabled)
{
    return SDL_GL_SetSwapInterval(enabled ? 1 : 0);
}
}
