#include "window.hpp"

#include "event.hpp"
#include "private/windowGraphics.hpp"
#include "util.hpp"
#include "windowpresentation.hpp"
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
bool linearOutput = false;
}

bool windowPresentation::linearColor() noexcept { return linearOutput; }

struct Window::State {
    SDL_Window* handle = nullptr;
    bool backgroundPending = false;
    std::unique_ptr<windowPresentation::FrameTarget> target;
    bool frameOpen = false;
    glm::ivec2 frameSize{0};

    void bindFrame(bool resize = true) const
    {
        linearOutput = frameOpen && target && target->linearColor();
        if (frameOpen && target) {
            target->bind();
            windowGraphics::viewport(frameSize.x, frameSize.y);
        } else {
            windowGraphics::bindDisplay(resize);
            int width = 0, height = 0;
            SDL_GetWindowSizeInPixels(handle, &width, &height);
            windowGraphics::viewport(width, height);
        }
    }
};

namespace {
struct Runtime {
    std::vector<Window*> windows;
    bool* selectedBackground = nullptr;
    void (*background)() = nullptr;
    void (*releaseBackground)() = nullptr;
    void (*releaseTextures)() = nullptr;
    void (*releaseGeometry)() = nullptr;
    void (*releaseDeviceState)() = nullptr;
    void (*beforeSwap)() = nullptr;
    windowPresentation::PrepareTarget prepare = nullptr;
    void (*resetPipeline)() = nullptr;
};
Runtime& runtime() { static Runtime state; return state; }

void require(bool success, const char* operation)
{
    if (!success) throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
}
bool has(WindowFlags value, WindowFlags bit) { return (value & bit) != WindowFlags::None; }
void validate(WindowFlags flags)
{
    constexpr auto supported = WindowFlags::Resizable | WindowFlags::Borderless |
        WindowFlags::Hidden | WindowFlags::Fullscreen | WindowFlags::AlwaysOnTop;
    if ((flags & ~supported) != WindowFlags::None)
        throw std::invalid_argument("Unsupported WindowFlags bits");
}
SDL_WindowFlags sdlFlags(WindowFlags flags)
{
    SDL_WindowFlags result = 0;
    if (has(flags, WindowFlags::Resizable)) result |= SDL_WINDOW_RESIZABLE;
    if (has(flags, WindowFlags::Borderless)) result |= SDL_WINDOW_BORDERLESS;
    if (has(flags, WindowFlags::Hidden)) result |= SDL_WINDOW_HIDDEN;
    if (has(flags, WindowFlags::Fullscreen)) result |= SDL_WINDOW_FULLSCREEN;
    if (has(flags, WindowFlags::AlwaysOnTop)) result |= SDL_WINDOW_ALWAYS_ON_TOP;
    return result;
}

}

Window::Window(const char* title, int width, int height, WindowFlags flags)
    : state_(std::make_unique<State>())
{
    validate(flags);
    if (!title || width <= 0 || height <= 0)
        throw std::invalid_argument("Window needs a title and positive dimensions");
    SDL_SetMainReady();
    require(SDL_InitSubSystem(SDL_INIT_VIDEO), "SDL video initialization");
    auto& state = runtime();
    try {
        // Grow the registry before selecting a new display so allocation failure
        // cannot disturb the current window or its in-progress frame.
        state.windows.push_back(this);
        state_->handle = windowGraphics::create(title, width, height, sdlFlags(flags));
        state.selectedBackground = &state_->backgroundPending;
        // create() has already sized the display. Avoid a second allocation
        // between attaching the window and completing construction.
        state_->bindFrame(false);
    } catch (...) {
        if (!state.windows.empty() && state.windows.back() == this) state.windows.pop_back();
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        throw;
    }
}

Window::~Window()
{
    state_->target.reset();
    EventBus::ReleaseWindow(id());
    auto& state = runtime();
    state.windows.erase(std::remove(state.windows.begin(), state.windows.end(), this), state.windows.end());
    if (state.selectedBackground == &state_->backgroundPending) state.selectedBackground = nullptr;
    if (state.windows.empty()) {
        linearOutput = false;
        if (state.resetPipeline) state.resetPipeline();
        if (state.releaseBackground) state.releaseBackground();
        if (state.releaseTextures) state.releaseTextures();
        if (state.releaseGeometry) state.releaseGeometry();
        if (state.releaseDeviceState) state.releaseDeviceState();
        windowGraphics::shutdown();
        EventBus::Reset();
        Engine::resetFrame();
    } else if (windowGraphics::selected(state_->handle)) {
        // Keep the common context current for remaining meshes and windows,
        // even if the remaining window has been logically closed/hidden.
        const auto open = std::find_if(state.windows.begin(), state.windows.end(),
                                      [](const Window* window) { return window->isOpen(); });
        auto& remaining = *(open == state.windows.end() ? state.windows.front() : *open)->state_;
        if (windowGraphics::select(remaining.handle)) {
            state.selectedBackground = &remaining.backgroundPending;
            remaining.bindFrame(false);
        }
    }
    windowGraphics::release(state_->handle);
    SDL_DestroyWindow(state_->handle);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void Window::select()
{
    if (!open_) throw std::logic_error("Cannot select a closed Window");
    require(windowGraphics::select(state_->handle), "Selecting window");
    runtime().selectedBackground = &state_->backgroundPending;
    state_->bindFrame();
}

WindowFlags Window::flags() const noexcept
{
    const auto actual = SDL_GetWindowFlags(state_->handle);
    auto result = WindowFlags::None;
    if (actual & SDL_WINDOW_RESIZABLE) result |= WindowFlags::Resizable;
    if (actual & SDL_WINDOW_BORDERLESS) result |= WindowFlags::Borderless;
    if (actual & SDL_WINDOW_HIDDEN) result |= WindowFlags::Hidden;
    if (actual & SDL_WINDOW_FULLSCREEN) result |= WindowFlags::Fullscreen;
    if (actual & SDL_WINDOW_ALWAYS_ON_TOP) result |= WindowFlags::AlwaysOnTop;
    return result;
}

void Window::editFlags(WindowFlags desired)
{
    validate(desired);
    if (!open_) throw std::logic_error("Cannot edit a closed Window");
    auto current = flags();
    if (has(current, WindowFlags::Fullscreen) && !has(desired, WindowFlags::Fullscreen)) {
        require(SDL_SetWindowFullscreen(state_->handle, false), "Leaving fullscreen");
        require(SDL_SyncWindow(state_->handle), "Synchronizing fullscreen");
    }
    if (has(current, WindowFlags::Borderless) != has(desired, WindowFlags::Borderless))
        require(SDL_SetWindowBordered(state_->handle, !has(desired, WindowFlags::Borderless)), "Window border");
    if (has(current, WindowFlags::Resizable) != has(desired, WindowFlags::Resizable))
        require(SDL_SetWindowResizable(state_->handle, has(desired, WindowFlags::Resizable)), "Window resizing");
    if (has(current, WindowFlags::AlwaysOnTop) != has(desired, WindowFlags::AlwaysOnTop))
        require(SDL_SetWindowAlwaysOnTop(state_->handle, has(desired, WindowFlags::AlwaysOnTop)), "Window always on top");
    if (!has(current, WindowFlags::Fullscreen) && has(desired, WindowFlags::Fullscreen)) {
        require(SDL_SetWindowFullscreen(state_->handle, true), "Entering fullscreen");
        require(SDL_SyncWindow(state_->handle), "Synchronizing fullscreen");
    }
    if (has(current, WindowFlags::Hidden) != has(desired, WindowFlags::Hidden)) {
        if (has(desired, WindowFlags::Hidden)) require(SDL_HideWindow(state_->handle), "Hiding window");
        else require(SDL_ShowWindow(state_->handle), "Showing window");
    }
}

glm::ivec2 Window::pixelSize() const
{
    glm::ivec2 size;
    require(SDL_GetWindowSizeInPixels(state_->handle, &size.x, &size.y), "Window pixel size");
    return size;
}

std::uint32_t Window::id() const noexcept { return SDL_GetWindowID(state_->handle); }

bool Window::canDraw() const
{
    if (!open_ || (SDL_GetWindowFlags(state_->handle) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)))
        return false;
    const auto size = pixelSize();
    return size.x > 0 && size.y > 0;
}

bool Window::beginFrame(const glm::vec4& clearColor)
{
    if (!canDraw()) return false;
    state_->frameOpen = false;
    select();
    if (auto prepare = runtime().prepare) {
        const auto size = pixelSize();
        prepare(state_->target, size.x, size.y);
        state_->frameSize = size;
        state_->frameOpen = true;
        if (state_->target) state_->bindFrame();
    }
    windowGraphics::clearFrame(clearColor);
    state_->backgroundPending = true;
    return true;
}

void Window::present()
{
    select();
    const bool drawable = canDraw();
    if (drawable) {
        windowPresentation::drawBackgroundIfPending();
        if (auto draw = runtime().beforeSwap) draw();
        if (state_->frameOpen && state_->target) {
            const auto size = pixelSize();
            windowGraphics::viewport(size.x, size.y);
            state_->target->finish();
        }
    }
    state_->frameOpen = false;
    state_->backgroundPending = false;
    linearOutput = false;
    windowGraphics::bindDisplay();
    if (drawable) require(windowGraphics::present(state_->handle), "Presenting window");
}

void windowPresentation::setGeometryCleanup(void (*release)()) noexcept
{
    runtime().releaseGeometry = release;
}

void windowPresentation::setTextureCleanup(void (*release)()) noexcept
{
    runtime().releaseTextures = release;
}

void windowPresentation::setFramePipeline(PrepareTarget prepare, void (*reset)()) noexcept
{
    runtime().prepare = prepare;
    runtime().resetPipeline = reset;
}

void windowPresentation::setBackground(void (*draw)(), void (*release)()) noexcept
{
    runtime().background = draw;
    runtime().releaseBackground = release;
}

void windowPresentation::drawBackgroundIfPending()
{
    auto& state = runtime();
    if (!state.selectedBackground || !*state.selectedBackground) return;
    // Consume before drawing because the background can use the ordinary mesh path.
    *state.selectedBackground = false;
    if (state.background) state.background();
}

void windowPresentation::setBeforeSwap(void (*draw)()) noexcept
{
    runtime().beforeSwap = draw;
}

void Window::close()
{
    if (!open_) return;
    require(SDL_HideWindow(state_->handle), "Closing window");
    open_ = false;
    EventBus::ReleaseWindow(id());
}

void Window::setTextInput(bool enabled)
{
    if (!open_) throw std::logic_error("Cannot edit a closed Window");
    if (enabled) require(SDL_StartTextInput(state_->handle), "Starting text input");
    else require(SDL_StopTextInput(state_->handle), "Stopping text input");
}

void Window::setRelativeMouseMode(bool enabled)
{
    if (!open_) throw std::logic_error("Cannot edit a closed Window");
    require(SDL_SetWindowRelativeMouseMode(state_->handle, enabled), "Setting relative mouse mode");
}

bool Window::setVSync(bool enabled)
{
    select();
    return windowGraphics::setVSync(enabled);
}

bool Window::pollEvents() { return EventBus::PollEvents(); }

bool Window::acceptsInput(std::uint32_t id)
{
    const auto& windows = runtime().windows;
    return std::any_of(windows.begin(), windows.end(), [id](const Window* window) {
        return window->isOpen() && window->id() == id;
    });
}

bool Window::processEvents()
{
    auto& windows = runtime().windows;
    if (EventBus::HasEvents(EventType::Quit)) {
        for (auto* window : windows) window->close();
    } else {
        for (const auto& event : EventBus::RetrieveResults(EventType::WindowClose))
            for (auto* window : windows)
                if (window->id() == event.windowId) window->close();
    }
    return std::any_of(windows.begin(), windows.end(), [](Window* window) { return window->isOpen(); });
}

void windowPresentation::setDeviceCleanup(void (*release)()) noexcept
{
    runtime().releaseDeviceState = release;
}
