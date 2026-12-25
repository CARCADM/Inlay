#pragma once

#include "engine_export.hpp"

#include <cstdint>
#include <memory>
#include <glm/glm.hpp>

class EventBus;

// Supported mutable window options. The backend supplies graphics flags internally.
enum class WindowFlags : std::uint32_t {
    None = 0,
    Resizable = 1 << 0,
    Borderless = 1 << 1,
    Hidden = 1 << 2,
    Fullscreen = 1 << 3,
    AlwaysOnTop = 1 << 4
};
constexpr WindowFlags operator|(WindowFlags a, WindowFlags b) noexcept
{
    return static_cast<WindowFlags>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
constexpr WindowFlags operator&(WindowFlags a, WindowFlags b) noexcept
{
    return static_cast<WindowFlags>(static_cast<std::uint32_t>(a) & static_cast<std::uint32_t>(b));
}
constexpr WindowFlags operator~(WindowFlags a) noexcept
{
    return static_cast<WindowFlags>(~static_cast<std::uint32_t>(a));
}
inline WindowFlags& operator|=(WindowFlags& a, WindowFlags b) noexcept { return a = a | b; }
inline WindowFlags& operator&=(WindowFlags& a, WindowFlags b) noexcept { return a = a & b; }

// All Window/Renderer operations belong on the main thread. Windows use one
// common graphics context, so any Renderer can be drawn in any live Window.
/** @brief Own a window using the common rendering context. Main-thread only; declare before meshes so meshes are destroyed first. */
class Window {
public:
    /** @brief Create/select a window and initialize graphics automatically. Width/height must be positive; combine options with |. */
    ENGINE_API Window(const char* title, int width = 800, int height = 600,
           WindowFlags flags = WindowFlags::Resizable);
    /** @brief Destroy the native window; the last Window also releases the context and resets events/input. */
    ENGINE_API ~Window();
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Window(const Window&) = delete;
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Window& operator=(const Window&) = delete;
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Window(Window&&) = delete;
    /** @brief Disabled to preserve unique ownership and stable instance identity. */
    Window& operator=(Window&&) = delete;

    /** @brief Select this window as the draw target and update its viewport. Closed windows throw logic_error. */
    ENGINE_API void select();
    /** @brief Select the supplied window instance as the rendering target. */
    static void select(Window& window) { window.select(); }

    // Replace all supported flags, not just the bits being added.
    /** @brief Replace the entire supported flag mask. A failed platform operation may leave earlier changes applied. */
    ENGINE_API void editFlags(WindowFlags flags);
    /** @brief Return the currently applied supported window flags. */
    ENGINE_API WindowFlags flags() const noexcept;
    /** @brief Return framebuffer pixel width/height for viewport and camera aspect calculations. */
    ENGINE_API glm::ivec2 pixelSize() const;
    /** @brief Return the window ID used to filter events and input queries. */
    ENGINE_API std::uint32_t id() const noexcept;
    /** @brief Enable or disable UTF-8 TextInput events for this window. */
    ENGINE_API void setTextInput(bool enabled);
    /** @brief Capture relative mouse movement for this window, hiding the cursor while active. */
    ENGINE_API void setRelativeMouseMode(bool enabled);
    /** @brief Select this window and request vertical sync. Returns false if the driver declines. */
    ENGINE_API bool setVSync(bool enabled);

    // Select, set viewport, clear color/depth; false if closed/hidden/minimized.
    /** @brief Select, update viewport, and clear color/depth. Return false for closed, hidden, minimized, or zero-size targets. */
    ENGINE_API bool beginFrame(const glm::vec4& clearColor = {0.55f, 0.72f, 0.88f, 1.0f});
    /** @brief Select this window. Draw registered meshes and swap only when drawable. Closed windows throw logic_error. */
    ENGINE_API void present();
    /** @brief Return whether the window is logically open; hidden windows still count as open. */
    bool isOpen() const noexcept { return open_; }
    /** @brief Hide and permanently close this instance, releasing its input state. Native resources remain alive until destruction. */
    ENGINE_API void close();

    // Compatibility alias for EventBus::PollEvents(). Call only one per frame.
    // Returns true while at least one window remains open (including hidden).
    /** @brief Compatibility alias of EventBus::PollEvents(). Call only one polling entry point per frame. */
    static ENGINE_API bool pollEvents();

private:
    friend class EventBus;
    static bool processEvents();
    static bool acceptsInput(std::uint32_t id);
    bool canDraw() const;
    struct State;
    std::unique_ptr<State> state_;
    bool open_ = true;
};
