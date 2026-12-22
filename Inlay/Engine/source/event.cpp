#include "event.hpp"
#include "util.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <array>
#include <bitset>
#include <unordered_map>
#include <utility>

namespace {
constexpr auto typeCount = static_cast<std::size_t>(EventType::Count);
constexpr auto keyCount = static_cast<std::size_t>(KeyCode::Count);
struct InputState {
    std::bitset<keyCount> held, down, up;
    Vector2 mouseDelta;
    float verticalScroll = 0.0f;
    bool retired = false;
};
struct Bus {
    std::vector<event_detail::Entry> entries;
    std::array<std::size_t, typeCount> first, latest, counts{};
    std::bitset<typeCount> present;
    std::unordered_map<std::uint32_t, InputState> inputs;
    InputState aggregate;
    Bus() { entries.reserve(256); first.fill(event_detail::end); latest.fill(event_detail::end); }
};
Bus& bus() { static Bus value; return value; }
void aggregateInputs()
{
    auto& state = bus();
    state.aggregate = {};
    for (const auto& pair : state.inputs) {
        state.aggregate.held |= pair.second.held;
        state.aggregate.down |= pair.second.down;
        state.aggregate.up |= pair.second.up;
        state.aggregate.mouseDelta = Math::add(state.aggregate.mouseDelta, pair.second.mouseDelta);
        state.aggregate.verticalScroll += pair.second.verticalScroll;
    }
}
bool release(std::uint32_t id, bool retire = false)
{
    auto it = bus().inputs.find(id);
    if (it == bus().inputs.end()) return false;
    auto& input = it->second;
    input.retired = input.retired || retire;
    if (input.held.none()) return false;
    input.up |= input.held;
    input.held.reset();
    return true;
}
void updateKey(InputState& input, const Event& event, bool down)
{
    const auto key = static_cast<std::size_t>(event.key);
    if (key == 0 || key >= keyCount) return;
    if (down) {
        if (!input.held[key] && !event.repeat) input.down.set(key);
        input.held.set(key);
    } else {
        if (input.held[key]) input.up.set(key);
        input.held.reset(key);
    }
}
KeyCode translateKey(SDL_Scancode scan)
{
    switch (scan) {
    case SDL_SCANCODE_A: return KeyCode::A;
    case SDL_SCANCODE_B: return KeyCode::B;
    case SDL_SCANCODE_C: return KeyCode::C;
    case SDL_SCANCODE_D: return KeyCode::D;
    case SDL_SCANCODE_E: return KeyCode::E;
    case SDL_SCANCODE_F: return KeyCode::F;
    case SDL_SCANCODE_G: return KeyCode::G;
    case SDL_SCANCODE_H: return KeyCode::H;
    case SDL_SCANCODE_I: return KeyCode::I;
    case SDL_SCANCODE_J: return KeyCode::J;
    case SDL_SCANCODE_K: return KeyCode::K;
    case SDL_SCANCODE_L: return KeyCode::L;
    case SDL_SCANCODE_M: return KeyCode::M;
    case SDL_SCANCODE_N: return KeyCode::N;
    case SDL_SCANCODE_O: return KeyCode::O;
    case SDL_SCANCODE_P: return KeyCode::P;
    case SDL_SCANCODE_Q: return KeyCode::Q;
    case SDL_SCANCODE_R: return KeyCode::R;
    case SDL_SCANCODE_S: return KeyCode::S;
    case SDL_SCANCODE_T: return KeyCode::T;
    case SDL_SCANCODE_U: return KeyCode::U;
    case SDL_SCANCODE_V: return KeyCode::V;
    case SDL_SCANCODE_W: return KeyCode::W;
    case SDL_SCANCODE_X: return KeyCode::X;
    case SDL_SCANCODE_Y: return KeyCode::Y;
    case SDL_SCANCODE_Z: return KeyCode::Z;
    case SDL_SCANCODE_0: return KeyCode::Digit0;
    case SDL_SCANCODE_1: return KeyCode::Digit1;
    case SDL_SCANCODE_2: return KeyCode::Digit2;
    case SDL_SCANCODE_3: return KeyCode::Digit3;
    case SDL_SCANCODE_4: return KeyCode::Digit4;
    case SDL_SCANCODE_5: return KeyCode::Digit5;
    case SDL_SCANCODE_6: return KeyCode::Digit6;
    case SDL_SCANCODE_7: return KeyCode::Digit7;
    case SDL_SCANCODE_8: return KeyCode::Digit8;
    case SDL_SCANCODE_9: return KeyCode::Digit9;
    case SDL_SCANCODE_ESCAPE: return KeyCode::Escape;
    case SDL_SCANCODE_RETURN: return KeyCode::Enter;
    case SDL_SCANCODE_TAB: return KeyCode::Tab;
    case SDL_SCANCODE_SPACE: return KeyCode::Space;
    case SDL_SCANCODE_BACKSPACE: return KeyCode::Backspace;
    case SDL_SCANCODE_DELETE: return KeyCode::Delete;
    case SDL_SCANCODE_INSERT: return KeyCode::Insert;
    case SDL_SCANCODE_HOME: return KeyCode::Home;
    case SDL_SCANCODE_END: return KeyCode::End;
    case SDL_SCANCODE_PAGEUP: return KeyCode::PageUp;
    case SDL_SCANCODE_PAGEDOWN: return KeyCode::PageDown;
    case SDL_SCANCODE_LEFT: return KeyCode::Left;
    case SDL_SCANCODE_RIGHT: return KeyCode::Right;
    case SDL_SCANCODE_UP: return KeyCode::Up;
    case SDL_SCANCODE_DOWN: return KeyCode::Down;
    case SDL_SCANCODE_LSHIFT: return KeyCode::LeftShift;
    case SDL_SCANCODE_RSHIFT: return KeyCode::RightShift;
    case SDL_SCANCODE_LCTRL: return KeyCode::LeftControl;
    case SDL_SCANCODE_RCTRL: return KeyCode::RightControl;
    case SDL_SCANCODE_LALT: return KeyCode::LeftAlt;
    case SDL_SCANCODE_RALT: return KeyCode::RightAlt;
    case SDL_SCANCODE_LGUI: return KeyCode::LeftSuper;
    case SDL_SCANCODE_RGUI: return KeyCode::RightSuper;
    case SDL_SCANCODE_CAPSLOCK: return KeyCode::CapsLock;
    case SDL_SCANCODE_NUMLOCKCLEAR: return KeyCode::NumLock;
    case SDL_SCANCODE_SCROLLLOCK: return KeyCode::ScrollLock;
    case SDL_SCANCODE_F1: return KeyCode::F1;
    case SDL_SCANCODE_F2: return KeyCode::F2;
    case SDL_SCANCODE_F3: return KeyCode::F3;
    case SDL_SCANCODE_F4: return KeyCode::F4;
    case SDL_SCANCODE_F5: return KeyCode::F5;
    case SDL_SCANCODE_F6: return KeyCode::F6;
    case SDL_SCANCODE_F7: return KeyCode::F7;
    case SDL_SCANCODE_F8: return KeyCode::F8;
    case SDL_SCANCODE_F9: return KeyCode::F9;
    case SDL_SCANCODE_F10: return KeyCode::F10;
    case SDL_SCANCODE_F11: return KeyCode::F11;
    case SDL_SCANCODE_F12: return KeyCode::F12;
    case SDL_SCANCODE_MINUS: return KeyCode::Minus;
    case SDL_SCANCODE_EQUALS: return KeyCode::Equals;
    case SDL_SCANCODE_LEFTBRACKET: return KeyCode::LeftBracket;
    case SDL_SCANCODE_RIGHTBRACKET: return KeyCode::RightBracket;
    case SDL_SCANCODE_BACKSLASH: return KeyCode::Backslash;
    case SDL_SCANCODE_SEMICOLON: return KeyCode::Semicolon;
    case SDL_SCANCODE_APOSTROPHE: return KeyCode::Apostrophe;
    case SDL_SCANCODE_GRAVE: return KeyCode::Grave;
    case SDL_SCANCODE_COMMA: return KeyCode::Comma;
    case SDL_SCANCODE_PERIOD: return KeyCode::Period;
    case SDL_SCANCODE_SLASH: return KeyCode::Slash;
    case SDL_SCANCODE_PRINTSCREEN: return KeyCode::PrintScreen;
    case SDL_SCANCODE_PAUSE: return KeyCode::Pause;
    case SDL_SCANCODE_KP_0: return KeyCode::Keypad0;
    case SDL_SCANCODE_KP_1: return KeyCode::Keypad1;
    case SDL_SCANCODE_KP_2: return KeyCode::Keypad2;
    case SDL_SCANCODE_KP_3: return KeyCode::Keypad3;
    case SDL_SCANCODE_KP_4: return KeyCode::Keypad4;
    case SDL_SCANCODE_KP_5: return KeyCode::Keypad5;
    case SDL_SCANCODE_KP_6: return KeyCode::Keypad6;
    case SDL_SCANCODE_KP_7: return KeyCode::Keypad7;
    case SDL_SCANCODE_KP_8: return KeyCode::Keypad8;
    case SDL_SCANCODE_KP_9: return KeyCode::Keypad9;
    case SDL_SCANCODE_KP_ENTER: return KeyCode::KeypadEnter;
    case SDL_SCANCODE_KP_PLUS: return KeyCode::KeypadPlus;
    case SDL_SCANCODE_KP_MINUS: return KeyCode::KeypadMinus;
    case SDL_SCANCODE_KP_MULTIPLY: return KeyCode::KeypadMultiply;
    case SDL_SCANCODE_KP_DIVIDE: return KeyCode::KeypadDivide;
    case SDL_SCANCODE_KP_PERIOD: return KeyCode::KeypadDecimal;
    default: return KeyCode::Unknown;
    }
}
KeyCode translateButton(Uint8 button)
{
    switch (button) {
    case SDL_BUTTON_LEFT: return KeyCode::MouseLeft;
    case SDL_BUTTON_MIDDLE: return KeyCode::MouseMiddle;
    case SDL_BUTTON_RIGHT: return KeyCode::MouseRight;
    case SDL_BUTTON_X1: return KeyCode::MouseBack;
    case SDL_BUTTON_X2: return KeyCode::MouseForward;
    default: return KeyCode::Unknown;
    }
}
EventType translateType(Uint32 type)
{
    switch (type) {
    case SDL_EVENT_QUIT: return EventType::Quit;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return EventType::WindowClose;
    case SDL_EVENT_WINDOW_SHOWN: return EventType::WindowShown;
    case SDL_EVENT_WINDOW_HIDDEN: return EventType::WindowHidden;
    case SDL_EVENT_WINDOW_MOVED: return EventType::WindowMoved;
    case SDL_EVENT_WINDOW_RESIZED: return EventType::WindowResized;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: return EventType::WindowPixelSizeChanged;
    case SDL_EVENT_WINDOW_MINIMIZED: return EventType::WindowMinimized;
    case SDL_EVENT_WINDOW_MAXIMIZED: return EventType::WindowMaximized;
    case SDL_EVENT_WINDOW_RESTORED: return EventType::WindowRestored;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: return EventType::FocusGained;
    case SDL_EVENT_WINDOW_FOCUS_LOST: return EventType::FocusLost;
    case SDL_EVENT_WINDOW_MOUSE_ENTER: return EventType::MouseEntered;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: return EventType::MouseLeft;
    case SDL_EVENT_WINDOW_DESTROYED: return EventType::WindowDestroyed;
    case SDL_EVENT_KEY_DOWN: return EventType::KeyDown;
    case SDL_EVENT_KEY_UP: return EventType::KeyUp;
    case SDL_EVENT_TEXT_INPUT: return EventType::TextInput;
    case SDL_EVENT_MOUSE_MOTION: return EventType::MouseMoved;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: return EventType::MouseDown;
    case SDL_EVENT_MOUSE_BUTTON_UP: return EventType::MouseUp;
    case SDL_EVENT_MOUSE_WHEEL: return EventType::MouseWheel;
    default: return EventType::Count;
    }
}
void store(Event event)
{
    auto& state = bus();
    const auto type = static_cast<std::size_t>(event.type);
    const auto index = state.entries.size();
    state.entries.push_back({std::move(event), event_detail::end});
    if (state.present[type]) state.entries[state.latest[type]].next = index;
    else state.first[type] = index;
    state.latest[type] = index;
    ++state.counts[type];
    state.present.set(type);
}
const InputState* inputFor(std::uint32_t windowId)
{
    if (windowId == 0) return &bus().aggregate;
    const auto it = bus().inputs.find(windowId);
    return it == bus().inputs.end() ? nullptr : &it->second;
}
}

bool EventBus::PollEvents()
{
    Engine::tickFrame();
    auto& state = bus();
    state.entries.clear();
    state.first.fill(event_detail::end);
    state.latest.fill(event_detail::end);
    state.counts.fill(0);
    state.present.reset();
    for (auto it = state.inputs.begin(); it != state.inputs.end();) {
        if (it->second.retired) it = state.inputs.erase(it);
        else {
            it->second.down.reset();
            it->second.up.reset();
            it->second.mouseDelta = {};
            it->second.verticalScroll = 0.0f;
            ++it;
        }
    }
    // SDL can still deliver queued input after close(). Keep the event history
    // without resurrecting held keys or mouse deltas for a retired window.
    const auto inputForEvent = [&](std::uint32_t id) -> InputState* {
        auto it = state.inputs.find(id);
        if (it != state.inputs.end()) return it->second.retired ? nullptr : &it->second;
        if (id && !Window::acceptsInput(id)) return nullptr;
        return &state.inputs[id];
    };
    SDL_Event raw;
    while (SDL_PollEvent(&raw)) {
        Event event;
        event.type = translateType(raw.type);
        if (event.type == EventType::Count) continue;
        event.timestampNanoseconds = raw.common.timestamp;
        if (raw.type >= SDL_EVENT_WINDOW_FIRST && raw.type <= SDL_EVENT_WINDOW_LAST) {
            event.windowId = raw.window.windowID;
            event.data1 = raw.window.data1;
            event.data2 = raw.window.data2;
        }
        switch (event.type) {
        case EventType::KeyDown:
        case EventType::KeyUp:
            event.windowId = raw.key.windowID;
            event.key = translateKey(raw.key.scancode);
            event.repeat = raw.key.repeat;
            if (auto* input = inputForEvent(event.windowId))
                updateKey(*input, event, event.type == EventType::KeyDown);
            break;
        case EventType::MouseDown:
        case EventType::MouseUp:
            event.windowId = raw.button.windowID;
            event.key = translateButton(raw.button.button);
            event.x = raw.button.x; event.y = raw.button.y;
            event.data1 = raw.button.clicks;
            if (auto* input = inputForEvent(event.windowId))
                updateKey(*input, event, event.type == EventType::MouseDown);
            break;
        case EventType::MouseMoved:
            event.windowId = raw.motion.windowID;
            event.x = raw.motion.x; event.y = raw.motion.y;
            event.deltaX = raw.motion.xrel; event.deltaY = raw.motion.yrel;
            if (auto* input = inputForEvent(event.windowId))
                input->mouseDelta = Math::add(input->mouseDelta, {event.deltaX, event.deltaY});
            break;
        case EventType::MouseWheel: {
            event.windowId = raw.wheel.windowID;
            const float direction = raw.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
            event.x = direction * raw.wheel.x; event.y = direction * raw.wheel.y;
            if (auto* input = inputForEvent(event.windowId)) input->verticalScroll += event.y;
            break;
        }
        case EventType::TextInput:
            event.windowId = raw.text.windowID;
            event.text = raw.text.text ? raw.text.text : "";
            break;
        case EventType::FocusLost:
        case EventType::WindowHidden:
        case EventType::WindowMinimized:
            release(event.windowId);
            break;
        case EventType::WindowClose:
        case EventType::WindowDestroyed:
            release(event.windowId, true);
            break;
        case EventType::Quit:
            for (auto& pair : state.inputs) release(pair.first, true);
            break;
        default: break;
        }
        store(std::move(event));
    }
    aggregateInputs();
    return Window::processEvents();
}

EventResults EventBus::RetrieveResults()
{
    const auto& entries = bus().entries;
    return EventResults(&entries, entries.empty() ? event_detail::end : 0, entries.size(), false);
}
EventResults EventBus::RetrieveResults(EventType type)
{
    const auto index = static_cast<std::size_t>(type);
    auto& state = bus();
    if (index >= typeCount) return EventResults(&state.entries, event_detail::end, 0, true);
    return EventResults(&state.entries, state.first[index], state.counts[index], true);
}
const Event* EventBus::RetrieveLatest()
{
    return bus().entries.empty() ? nullptr : &bus().entries.back().event;
}
const Event* EventBus::RetrieveLatest(EventType type)
{
    const auto index = static_cast<std::size_t>(type);
    return HasEvents(type) ? &bus().entries[bus().latest[index]].event : nullptr;
}
bool EventBus::HasEvents(EventType type)
{
    const auto index = static_cast<std::size_t>(type);
    return index < typeCount && bus().present[index];
}
void EventBus::ReleaseWindow(std::uint32_t id)
{
    if (release(id, true)) aggregateInputs();
}
void EventBus::Reset()
{
    auto& state = bus();
    state.entries.clear(); state.present.reset();
    state.first.fill(event_detail::end); state.latest.fill(event_detail::end); state.counts.fill(0);
    state.inputs.clear(); state.aggregate = {};
}
bool Input::GetDown(KeyCode key, std::uint32_t windowId)
{
    const auto index = static_cast<std::size_t>(key);
    const auto* input = inputFor(windowId);
    return input && index > 0 && index < keyCount && input->down[index];
}
bool Input::GetUp(KeyCode key, std::uint32_t windowId)
{
    const auto index = static_cast<std::size_t>(key);
    const auto* input = inputFor(windowId);
    return input && index > 0 && index < keyCount && input->up[index];
}
bool Input::GetPressed(KeyCode key, std::uint32_t windowId)
{
    const auto index = static_cast<std::size_t>(key);
    const auto* input = inputFor(windowId);
    return input && index > 0 && index < keyCount && input->held[index];
}

Vector2 Input::GetMouseDelta(std::uint32_t windowId)
{
    const auto* input = inputFor(windowId);
    return input ? input->mouseDelta : Vector2{};
}

int Input::GetMouseScroll(std::uint32_t windowId)
{
    const auto* input = inputFor(windowId);
    if (!input) return 0;
    return (input->verticalScroll > 0.0f) - (input->verticalScroll < 0.0f);
}
