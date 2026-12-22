#include "bindingValues.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace LuaBinding {
namespace {
constexpr const char* keys[] = {
    "Unknown", "A", "B", "C", "D", "E",
    "F", "G", "H", "I", "J", "K",
    "L", "M", "N", "O", "P", "Q",
    "R", "S", "T", "U", "V", "W",
    "X", "Y", "Z", "Digit0", "Digit1", "Digit2",
    "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8",
    "Digit9", "Escape", "Enter", "Tab", "Space", "Backspace",
    "Delete", "Insert", "Home", "End", "PageUp", "PageDown",
    "Left", "Right", "Up", "Down", "LeftShift", "RightShift",
    "LeftControl", "RightControl", "LeftAlt", "RightAlt", "LeftSuper", "RightSuper",
    "CapsLock", "NumLock", "ScrollLock", "F1", "F2", "F3",
    "F4", "F5", "F6", "F7", "F8", "F9",
    "F10", "F11", "F12", "Minus", "Equals", "LeftBracket",
    "RightBracket", "Backslash", "Semicolon", "Apostrophe", "Grave", "Comma",
    "Period", "Slash", "PrintScreen", "Pause", "Keypad0", "Keypad1",
    "Keypad2", "Keypad3", "Keypad4", "Keypad5", "Keypad6", "Keypad7",
    "Keypad8", "Keypad9", "KeypadEnter", "KeypadPlus", "KeypadMinus", "KeypadMultiply",
    "KeypadDivide", "KeypadDecimal", "MouseLeft", "MouseMiddle", "MouseRight", "MouseBack",
    "MouseForward",
};
static_assert(sizeof(keys) / sizeof(*keys) == static_cast<int>(KeyCode::Count));

constexpr const char* eventNames[] = {
    "Quit", "WindowClose", "WindowShown", "WindowHidden",
    "WindowMoved", "WindowResized", "WindowPixelSizeChanged", "WindowMinimized",
    "WindowMaximized", "WindowRestored", "FocusGained", "FocusLost",
    "MouseEntered", "MouseLeft", "WindowDestroyed", "KeyDown",
    "KeyUp", "TextInput", "MouseMoved", "MouseDown",
    "MouseUp", "MouseWheel",
};
static_assert(sizeof(eventNames) / sizeof(*eventNames) == static_cast<int>(EventType::Count));

KeyCode key(lua_State* lua)
{
    static const auto codes = [] {
        std::unordered_map<std::string_view, KeyCode> result;
        for (int i = 1; i < static_cast<int>(KeyCode::Count); ++i)
            result.emplace(keys[i], static_cast<KeyCode>(i));
        return result;
    }();
    const auto name = text(lua, 1);
    const auto found = codes.find(name);
    if (found == codes.end()) throw std::invalid_argument("Unknown key: " + name);
    return found->second;
}

EventType eventType(lua_State* lua)
{
    const auto name = text(lua, 1);
    for (int i = 0; i < static_cast<int>(EventType::Count); ++i)
        if (name == eventNames[i]) return static_cast<EventType>(i);
    throw std::invalid_argument("Unknown event type: " + name);
}

void pushEvent(lua_State* lua, const Event& event)
{
    lua_createtable(lua, 0, 12);
    auto field = [&](const char* name) { lua_setfield(lua, -2, name); };
    lua_pushstring(lua, eventNames[static_cast<int>(event.type)]);
    field("type");
    lua_pushstring(lua, keys[static_cast<int>(event.key)]);
    field("key");
    lua_pushinteger(lua, event.windowId);
    field("windowId");
    lua_pushinteger(lua, static_cast<lua_Integer>(event.timestampNanoseconds));
    field("timestampNanoseconds");
    lua_pushboolean(lua, event.repeat);
    field("isRepeat");
    lua_pushinteger(lua, event.data1);
    field("data1");
    lua_pushinteger(lua, event.data2);
    field("data2");
    lua_pushnumber(lua, event.x);
    field("x");
    lua_pushnumber(lua, event.y);
    field("y");
    lua_pushnumber(lua, event.deltaX);
    field("deltaX");
    lua_pushnumber(lua, event.deltaY);
    field("deltaY");
    lua_pushlstring(lua, event.text.data(), event.text.size());
    field("text");
}

int results(lua_State* lua, Bindings&)
{
    const auto events = lua_isnoneornil(lua, 1) ? EventBus::RetrieveResults()
                                                : EventBus::RetrieveResults(eventType(lua));
    lua_createtable(lua, static_cast<int>(events.size()), 0);
    lua_Integer index = 1;
    for (const auto& event : events) {
        pushEvent(lua, event);
        lua_rawseti(lua, -2, index++);
    }
    return 1;
}

int latest(lua_State* lua, Bindings&)
{
    const auto* event = lua_isnoneornil(lua, 1) ? EventBus::RetrieveLatest()
                                                : EventBus::RetrieveLatest(eventType(lua));
    if (event) pushEvent(lua, *event);
    else lua_pushnil(lua);
    return 1;
}

int hasEvents(lua_State* lua, Bindings&)
{
    lua_pushboolean(lua, EventBus::HasEvents(eventType(lua)));
    return 1;
}

template<auto query>
int input(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, query(key(lua), current(scene).id()));
    return 1;
}

int mouseDelta(lua_State* lua, Bindings& scene)
{
    const auto delta = Input::GetMouseDelta(current(scene).id());
    lua_pushnumber(lua, delta.x);
    lua_pushnumber(lua, delta.y);
    return 2;
}

int mouseScroll(lua_State* lua, Bindings& scene)
{
    lua_pushinteger(lua, Input::GetMouseScroll(current(scene).id()));
    return 1;
}

int capture(lua_State* lua, Bindings& scene)
{
    current(scene).setRelativeMouseMode(boolean(lua));
    return 0;
}

Window* findWindow(Bindings& scene, lua_Integer id)
{
    if (scene.window && scene.window->id() == id) return scene.window;
    for (auto& extra : scene.secondary)
        if (extra.id() == id) return &extra;
    return nullptr;
}

int mainWindow(lua_State* lua, Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Window unavailable before Start");
    lua_pushinteger(lua, scene.window->id());
    return 1;
}

int windowId(lua_State* lua, Bindings& scene)
{
    lua_pushinteger(lua, current(scene).id());
    return 1;
}

int isOpen(lua_State* lua, Bindings& scene)
{
    const auto* window = lua_isnoneornil(lua, 1) ? scene.selected : findWindow(scene, integer(lua, 1));
    lua_pushboolean(lua, window && window->isOpen());
    return 1;
}

int selectWindow(lua_State* lua, Bindings& scene)
{
    auto* target = findWindow(scene, integer(lua, 1));
    if (!target || !target->isOpen()) throw std::invalid_argument("Unknown or closed window");
    scene.select(*target);
    return 0;
}

int closeWindow(lua_State*, Bindings& scene)
{
    current(scene).close();
    scene.drawing = false;
    if (scene.selected != scene.window && scene.window->isOpen()) scene.select(*scene.window);
    return 0;
}

int pixelSize(lua_State* lua, Bindings& scene)
{
    const auto size = current(scene).pixelSize();
    lua_pushinteger(lua, size.x);
    lua_pushinteger(lua, size.y);
    return 2;
}

int flags(lua_State* lua, Bindings& scene)
{
    lua_pushinteger(lua, static_cast<lua_Integer>(current(scene).flags()));
    return 1;
}

WindowFlags checkedFlags(lua_Integer mask)
{
    if (mask < 0 || mask > std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("Window flags must be an unsigned 32-bit mask");
    return static_cast<WindowFlags>(mask);
}

int editFlags(lua_State* lua, Bindings& scene)
{
    current(scene).editFlags(checkedFlags(integer(lua, 1)));
    return 0;
}

int createWindow(lua_State* lua, Bindings& scene)
{
    auto& previous = current(scene);
    const Options options(lua, 1);
    const auto title = options.name("title", "Game");
    const auto width = options.get<lua_Integer>("width", 800, integer);
    const auto height = options.get<lua_Integer>("height", 600, integer);
    const auto mask = options.get("flags", static_cast<lua_Integer>(WindowFlags::Resizable), integer);
    const bool vsync = options.flag("vsync", true);
    if (title.find('\0') != std::string::npos || width < 1 || height < 1 ||
        width > std::numeric_limits<int>::max() || height > std::numeric_limits<int>::max())
        throw std::invalid_argument("Invalid window title or dimensions");
    auto& extra = scene.secondary.emplace_back(title.c_str(), static_cast<int>(width),
                                               static_cast<int>(height), checkedFlags(mask));
    try {
        extra.setVSync(vsync);
        previous.select();
    } catch (...) {
        scene.secondary.pop_back();
        throw;
    }
    lua_pushinteger(lua, extra.id());
    return 1;
}

int vsync(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, current(scene).setVSync(boolean(lua)));
    return 1;
}

int textInput(lua_State* lua, Bindings& scene)
{
    current(scene).setTextInput(boolean(lua));
    return 0;
}

template<auto getTime>
int deltaTime(lua_State* lua, Bindings&)
{
    lua_pushnumber(lua, getTime());
    return 1;
}

int add(lua_State* lua, Bindings&)
{
    if (lua_rawlen(lua, 1) == 2) pushVector(lua, Math::add(vector2At(lua, 1), vector2At(lua, 2)));
    else pushVector(lua, Math::add(vectorAt(lua, 1), vectorAt(lua, 2)));
    return 1;
}

int multiply(lua_State* lua, Bindings&)
{
    const float factor = number(lua, 2);
    if (lua_rawlen(lua, 1) == 2) pushVector(lua, Math::multiply(vector2At(lua, 1), factor));
    else pushVector(lua, Math::multiply(vectorAt(lua, 1), factor));
    return 1;
}

int dot(lua_State* lua, Bindings&)
{
    if (lua_rawlen(lua, 1) == 2) lua_pushnumber(lua, Math::dot(vector2At(lua, 1), vector2At(lua, 2)));
    else lua_pushnumber(lua, Math::dot(vectorAt(lua, 1), vectorAt(lua, 2)));
    return 1;
}

int cross(lua_State* lua, Bindings&)
{
    pushVector(lua, Math::cross(vectorAt(lua, 1), vectorAt(lua, 2)));
    return 1;
}

int length(lua_State* lua, Bindings&)
{
    if (lua_rawlen(lua, 1) == 2) lua_pushnumber(lua, Math::length(vector2At(lua, 1)));
    else lua_pushnumber(lua, Math::length(vectorAt(lua, 1)));
    return 1;
}

int normalize(lua_State* lua, Bindings&)
{
    if (lua_rawlen(lua, 1) == 4) pushQuaternion(lua, Math::normalize(quaternionAt(lua, 1)));
    else if (lua_rawlen(lua, 1) == 2) pushVector(lua, Math::normalize(vector2At(lua, 1)));
    else pushVector(lua, Math::normalize(vectorAt(lua, 1)));
    return 1;
}

int compose(lua_State* lua, Bindings&)
{
    pushQuaternion(lua, Math::compose(quaternionAt(lua, 1), quaternionAt(lua, 2)));
    return 1;
}

int fromEulerDegrees(lua_State* lua, Bindings&)
{
    pushQuaternion(lua, Math::fromEulerDegrees(vectorAt(lua, 1)));
    return 1;
}

int toEulerDegrees(lua_State* lua, Bindings&)
{
    pushVector(lua, Math::toEulerDegrees(quaternionAt(lua, 1)));
    return 1;
}

int rotate(lua_State* lua, Bindings&)
{
    if (lua_rawlen(lua, 1) == 2) pushVector(lua, Math::rotate(vector2At(lua, 1), number(lua, 2)));
    else pushVector(lua, Math::rotate(vectorAt(lua, 1), quaternionAt(lua, 2)));
    return 1;
}

template<auto operation>
int scalar(lua_State* lua, Bindings&)
{
    lua_pushnumber(lua, operation(number(lua, 1)));
    return 1;
}
}

void installEngine(lua_State* lua)
{
    const luaL_Reg controls[] = {
        {"GetDown", invoke<input<Input::GetDown>>}, {"GetUp", invoke<input<Input::GetUp>>},
        {"GetPressed", invoke<input<Input::GetPressed>>}, {"GetMouseDelta", invoke<mouseDelta>},
        {"GetMouseScroll", invoke<mouseScroll>}, {"capture", invoke<capture>},
        {"close", invoke<closeWindow>}, {nullptr, nullptr}
    };
    const luaL_Reg bus[] = {
        {"RetrieveResults", invoke<results>}, {"RetrieveLatest", invoke<latest>},
        {"HasEvents", invoke<hasEvents>}, {nullptr, nullptr}
    };
    const luaL_Reg windows[] = {
        {"main", invoke<mainWindow>}, {"id", invoke<windowId>}, {"create", invoke<createWindow>},
        {"select", invoke<selectWindow>}, {"isOpen", invoke<isOpen>}, {"close", invoke<closeWindow>},
        {"pixelSize", invoke<pixelSize>}, {"flags", invoke<flags>}, {"editFlags", invoke<editFlags>},
        {"setVSync", invoke<vsync>}, {"setTextInput", invoke<textInput>}, {nullptr, nullptr}
    };
    const luaL_Reg time[] = {
        {"GetDeltaTime", invoke<deltaTime<Engine::GetDeltaTime>>},
        {"GetDeltaTimeF", invoke<deltaTime<Engine::GetDeltaTimeF>>}, {nullptr, nullptr}
    };
    const luaL_Reg math[] = {
        {"add", invoke<add>}, {"multiply", invoke<multiply>}, {"dot", invoke<dot>},
        {"cross", invoke<cross>}, {"length", invoke<length>}, {"normalize", invoke<normalize>},
        {"compose", invoke<compose>}, {"rotate", invoke<rotate>},
        {"fromEulerDegrees", invoke<fromEulerDegrees>}, {"toEulerDegrees", invoke<toEulerDegrees>},
        {"radians", invoke<scalar<Math::radians>>}, {"degrees", invoke<scalar<Math::degrees>>},
        {"sin", invoke<scalar<Math::sin>>}, {"cos", invoke<scalar<Math::cos>>},
        {"sqrt", invoke<scalar<Math::sqrt>>}, {nullptr, nullptr}
    };
    installTable(lua, "Input", controls);
    installTable(lua, "EventBus", bus);
    installTable(lua, "Window", windows);
    installTable(lua, "Engine", time);
    installTable(lua, "Math", math);

    lua_newtable(lua);
    auto flag = [&](const char* name, WindowFlags value) {
        lua_pushinteger(lua, static_cast<lua_Integer>(value));
        lua_setfield(lua, -2, name);
    };
    flag("None", WindowFlags::None);
    flag("Resizable", WindowFlags::Resizable);
    flag("Borderless", WindowFlags::Borderless);
    flag("Hidden", WindowFlags::Hidden);
    flag("Fullscreen", WindowFlags::Fullscreen);
    flag("AlwaysOnTop", WindowFlags::AlwaysOnTop);
    lua_setglobal(lua, "WindowFlags");
}
}

void Bindings::select(Window& target)
{
    if (!updating) {
        target.select();
    } else if (std::any_of(targets.begin(), targets.end(), [&](const FrameTarget& frame) {
        return frame.window == &target;
    })) {
        target.select();
        drawing = true;
    } else {
        drawing = target.beginFrame(background);
        if (drawing) targets.push_back({&target, std::nullopt});
    }
    selected = &target;
}

void Bindings::recordCamera()
{
    if (!drawing) return;
    for (auto& frame : targets) {
        if (frame.window == selected) {
            frame.view = CameraState{camera.transform, camera.projection};
            return;
        }
    }
}

void Bindings::beginFrame()
{
    shadowsPrepared = false;
    selected = window;
    secondary.remove_if([](const Window& extra) { return !extra.isOpen(); });
    updating = true;
    select(*window);
}

bool Bindings::present()
{
    bool swapped = false;
    // Each swap draws the global buffer. Use the window's requested view, falling
    // back to the shared camera for scripts that only set it once per update.
    const CameraState shared{camera.transform, camera.projection};
    for (const auto& frame : targets) {
        if (!frame.window->isOpen()) continue;
        const auto& view = frame.view ? *frame.view : shared;
        camera.transform = view.transform;
        camera.projection = view.projection;
        frame.window->present();
        swapped = true;
    }
    camera.transform = shared.transform;
    camera.projection = shared.projection;
    targets.clear();
    updating = false;
    drawing = false;
    return swapped;
}
