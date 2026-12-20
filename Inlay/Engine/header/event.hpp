#pragma once

#include "engine_export.hpp"

#include "transform.hpp"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

enum class EventType {
    Quit, WindowClose, WindowShown, WindowHidden, WindowMoved, WindowResized,
    WindowPixelSizeChanged, WindowMinimized, WindowMaximized, WindowRestored,
    FocusGained, FocusLost, MouseEntered, MouseLeft, WindowDestroyed,
    KeyDown, KeyUp, TextInput, MouseMoved, MouseDown, MouseUp, MouseWheel, Count
};

// Physical keyboard positions (A..Z use the US layout), independent of text input.
enum class KeyCode {
    Unknown, A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit0, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
    Escape, Enter, Tab, Space, Backspace, Delete, Insert, Home, End, PageUp, PageDown,
    Left, Right, Up, Down, LeftShift, RightShift, LeftControl, RightControl,
    LeftAlt, RightAlt, LeftSuper, RightSuper, CapsLock, NumLock, ScrollLock,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Minus, Equals, LeftBracket, RightBracket, Backslash, Semicolon, Apostrophe,
    Grave, Comma, Period, Slash, PrintScreen, Pause,
    Keypad0, Keypad1, Keypad2, Keypad3, Keypad4, Keypad5, Keypad6, Keypad7,
    Keypad8, Keypad9, KeypadEnter, KeypadPlus, KeypadMinus, KeypadMultiply,
    KeypadDivide, KeypadDecimal,
    MouseLeft, MouseMiddle, MouseRight, MouseBack, MouseForward, Count
};

/** @brief Owned translated event payload. Copy to retain beyond the next poll/reset; windowId identifies the source. */
struct Event {
    EventType type = EventType::Quit;
    std::uint32_t windowId = 0; // 0 for application-wide events
    std::uint64_t timestampNanoseconds = 0;
    KeyCode key = KeyCode::Unknown;
    bool repeat = false;
    int data1 = 0, data2 = 0; // window position/size, or mouse click count in data1
    float x = 0, y = 0; // mouse position, or wheel amount
    float deltaX = 0, deltaY = 0; // relative mouse movement
    std::string text; // owned UTF-8 text for TextInput
};

namespace event_detail {
constexpr std::size_t end = static_cast<std::size_t>(-1);
struct Entry { Event event; std::size_t next = end; };
}

// Borrowed, allocation-free range. Invalidated by the next poll/reset.
/** @brief Allocation-free borrowed event range in arrival order. Invalidated by polling, reset, or last-window destruction. */
class EventResults {
public:
    /** @brief Read-only forward iterator into a borrowed event range; shares its lifetime restrictions. */
    class Iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = Event;
        using difference_type = std::ptrdiff_t;
        using pointer = const Event*;
        using reference = const Event&;
        reference operator*() const { return (*entries_)[index_].event; }
        pointer operator->() const { return &**this; }
        Iterator& operator++()
        {
            index_ = filtered_ ? (*entries_)[index_].next : index_ + 1;
            if (index_ >= entries_->size()) index_ = event_detail::end;
            return *this;
        }
        Iterator operator++(int) { auto old = *this; ++*this; return old; }
        bool operator==(const Iterator& other) const { return entries_ == other.entries_ && index_ == other.index_; }
        bool operator!=(const Iterator& other) const { return !(*this == other); }
        Iterator() = default;
    private:
        friend class EventResults;
        Iterator(const std::vector<event_detail::Entry>* entries, std::size_t index, bool filtered)
            : entries_(entries), index_(index), filtered_(filtered) {}
        const std::vector<event_detail::Entry>* entries_ = nullptr;
        std::size_t index_ = event_detail::end;
        bool filtered_ = false;
    };
    /** @brief Return an iterator to the first event in this borrowed range. */
    Iterator begin() const { return Iterator(entries_, first_, filtered_); }
    /** @brief Return the past-the-end iterator; do not dereference it. */
    Iterator end() const { return Iterator(entries_, event_detail::end, filtered_); }
    /** @brief Return whether this range contains no events. */
    bool empty() const { return count_ == 0; }
    /** @brief Return the number of events in this range in constant time. */
    std::size_t size() const { return count_; }
private:
    friend class EventBus;
    EventResults(const std::vector<event_detail::Entry>* entries, std::size_t first,
                 std::size_t count, bool filtered)
        : entries_(entries), first_(first), count_(count), filtered_(filtered) {}
    const std::vector<event_detail::Entry>* entries_;
    std::size_t first_, count_;
    bool filtered_;
};

class Window;

/** @brief Main-thread frame event storage with non-consuming retrieval and per-type indexing. Poll once per application frame. */
class EventBus {
public:
    // Call once per application frame on the main thread. Stores translated
    // events, updates input, then applies window close/quit requests.
    // Returns true if at least one managed window remains open.
    /** @brief Replace the event batch, update input edges/held state, then apply close/quit requests. Return whether any managed window remains open. */
    static ENGINE_API bool PollEvents();
    /** @brief Return all current events in arrival order without consuming them. View expires at next poll/reset. */
    static ENGINE_API EventResults RetrieveResults();
    /** @brief Return current events of this type without scanning unrelated types. Unknown types return an empty view. */
    static ENGINE_API EventResults RetrieveResults(EventType type);
    /** @brief Return the most recent event, or nullptr. Borrowed pointer expires at next poll/reset. */
    static ENGINE_API const Event* RetrieveLatest();
    /** @brief Return the most recent event of this type, or nullptr. Does not consume it. */
    static ENGINE_API const Event* RetrieveLatest(EventType type);
    /** @brief Return whether the current batch contains this event type; constant-time lookup. */
    static ENGINE_API bool HasEvents(EventType type);
    /** @brief Discard current events and all input state, invalidating borrowed results. No synthetic key presses are generated. */
    static ENGINE_API void Reset();
private:
    friend class Window;
    static void ReleaseWindow(std::uint32_t windowId);
};

/** @brief Main-thread keyboard/mouse state queries. Optional windowId=0 aggregates all windows; queries do not consume state. */
class Input {
public:
    // windowId=0 aggregates all windows. Queries do not consume state.
    /** @brief Return whether key/button was newly pressed this poll. Repeats do not retrigger; windowId=0 means any window. */
    static ENGINE_API bool GetDown(KeyCode key, std::uint32_t windowId = 0);
    /** @brief Return whether key/button was released this poll, including focus/close releases. windowId=0 means any window. */
    static ENGINE_API bool GetUp(KeyCode key, std::uint32_t windowId = 0);
    /** @brief Return whether key/button remains held after polling. windowId=0 means held in any window. */
    static ENGINE_API bool GetPressed(KeyCode key, std::uint32_t windowId = 0);

    /** @brief Return summed relative mouse movement for this poll, with +Y down. */
    static ENGINE_API Vector2 GetMouseDelta(std::uint32_t windowId = 0);
    /** @brief Return the sign of net vertical scroll this poll: +1 up, -1 down, or 0. */
    static ENGINE_API int GetMouseScroll(std::uint32_t windowId = 0);
    /** @brief Return whether the left mouse button was newly pressed this poll. */
    static bool GetMouseLeftDown(std::uint32_t windowId = 0) { return GetDown(KeyCode::MouseLeft, windowId); }
    /** @brief Return whether the middle mouse button was newly pressed this poll. */
    static bool GetMouseMiddleDown(std::uint32_t windowId = 0) { return GetDown(KeyCode::MouseMiddle, windowId); }
    /** @brief Return whether the right mouse button was newly pressed this poll. */
    static bool GetMouseRightDown(std::uint32_t windowId = 0) { return GetDown(KeyCode::MouseRight, windowId); }
    /** @brief Return whether the back mouse button was newly pressed this poll. */
    static bool GetMouseBackDown(std::uint32_t windowId = 0) { return GetDown(KeyCode::MouseBack, windowId); }
    /** @brief Return whether the forward mouse button was newly pressed this poll. */
    static bool GetMouseForwardDown(std::uint32_t windowId = 0) { return GetDown(KeyCode::MouseForward, windowId); }
};
