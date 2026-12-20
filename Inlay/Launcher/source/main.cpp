#include "Inlay.hpp"
#include "bindings.hpp"

#include <optional>

#include <lua.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace {
namespace fs = std::filesystem;

fs::path applicationDirectory()
{
    std::array<wchar_t, 32768> buffer{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size())
        throw std::runtime_error("Could not locate the launcher executable");
    return fs::path(buffer.data()).parent_path();
}

// Run validation and table access inside a protected Lua call. The two closures
// retain the ordered script tables for the lifetime of the application.
constexpr char lifecycle[] = R"lua(
local config = ...
assert(type(config) == "table", "Main must return a configuration table")
local window = config.window
if window == nil then window = {} end
assert(type(window) == "table", "window must be a table")
local function dimension(value, fallback, name)
    if value == nil then return fallback end
    assert(math.type(value) == "integer" and value > 0 and value <= 2147483647,
           name .. " must be a positive integer")
    return value
end
local title = window.title
if title == nil then title = "Game" end
assert(type(title) == "string" and not title:find("%z"), "window.title must be a string without NUL")
local vsync = window.vsync
if vsync == nil then vsync = true end
assert(type(vsync) == "boolean", "window.vsync must be a boolean")
local flags = window.flags
if flags == nil then flags = WindowFlags.Resizable end
assert(math.type(flags) == "integer" and flags >= 0 and flags <= 0xffffffff,
       "window.flags must be a WindowFlags bit mask")

local scripts = config.scripts
assert(type(scripts) == "table", "scripts must be an ordered array of tables")
local count = #scripts
for key in pairs(scripts) do
    assert(math.type(key) == "integer" and key >= 1 and key <= count, "scripts must be a dense array")
end
-- A final unparenthesized require in a Lua 5.4 array also returns its loader path.
if count > 1 and type(scripts[count]) == "string" then
    for name, module in pairs(package.loaded) do
        if type(name) == "string" and module == scripts[count - 1]
           and package.searchpath(name, package.path) == scripts[count] then
            count = count - 1
            break
        end
    end
end
local ordered = {}
for i = 1, count do
    local script = scripts[i]
    assert(type(script) == "table", "scripts[" .. i .. "] must be a table")
    for _, key in ipairs({"Start", "Update"}) do
        assert(script[key] == nil or type(script[key]) == "function",
               "scripts[" .. i .. "]." .. key .. " must be a function")
    end
    ordered[i] = script
end
local function start()
    for _, script in ipairs(ordered) do
        if script.Start then script.Start() end
    end
end
local function update(deltaTime)
    for _, script in ipairs(ordered) do
        if script.Update then script.Update(deltaTime) end
    end
end
return start, update, title, dimension(window.width, 800, "window.width"),
       dimension(window.height, 600, "window.height"), vsync, flags
)lua";

int traceback(lua_State* state)
{
    const char* message = lua_tostring(state, 1);
    luaL_traceback(state, state, message ? message : "Lua raised a non-string error", 1);
    return 1;
}

void checkLua(lua_State* state, int status, const char* context)
{
    if (status == LUA_OK) return;
    const char* error = lua_tostring(state, -1);
    throw std::runtime_error(std::string(context) + ": " + (error ? error : "unknown Lua error"));
}

void run(const fs::path& directory)
{
    // Relative Lua file operations, including io.open, use the same project root.
    fs::current_path(directory);
    Assets::setRoot(directory / "assets");
    const bool release = fs::is_regular_file("Main.luac");
    const char* entry = release ? "Main.luac" : "Main.lua";
    if (!fs::is_regular_file(entry))
        throw std::runtime_error("Expected Main.luac or Main.lua in " + directory.u8string());

    std::optional<Window> windowOwner;
    Bindings bindings;
    std::unique_ptr<lua_State, decltype(&lua_close)> owner(luaL_newstate(), lua_close);
    if (!owner) throw std::runtime_error("Could not create Lua state");
    lua_State* lua = owner.get();
    lua_pushboolean(lua, 1);
    lua_setfield(lua, LUA_REGISTRYINDEX, "LUA_NOENV");
    luaL_openlibs(lua);
    bindings.install(lua);
    lua_getglobal(lua, "package");
    lua_pushstring(lua, release ?
        "./assets/?.luac;./assets/?/init.luac;./?.luac;./?/init.luac" :
        "./assets/?.lua;./assets/?/init.lua;./?.lua;./?/init.lua");
    lua_setfield(lua, -2, "path");
    lua_pushliteral(lua, "");
    lua_setfield(lua, -2, "cpath");
    lua_pop(lua, 1);

    lua_pushcfunction(lua, traceback);
    const int handler = lua_gettop(lua);
    checkLua(lua, luaL_loadbufferx(lua, lifecycle, sizeof(lifecycle) - 1, "=Game launcher", "t"), "Launcher");
    checkLua(lua, luaL_loadfilex(lua, entry, release ? "b" : "t"), entry);
    checkLua(lua, lua_pcall(lua, 0, 1, handler), entry);
    checkLua(lua, lua_pcall(lua, 1, 7, handler), "Application configuration");

    const int start = handler + 1;
    const int update = start + 1;
    const char* title = lua_tostring(lua, -5);
    const int width = static_cast<int>(lua_tointeger(lua, -4));
    const int height = static_cast<int>(lua_tointeger(lua, -3));
    const bool vsync = lua_toboolean(lua, -2) != 0;
    const auto flags = static_cast<WindowFlags>(lua_tointeger(lua, -1));
    Window& window = windowOwner.emplace(title, width, height, flags);
    bindings.window = &window;
    bindings.selected = &window;
    if (!window.setVSync(vsync))
        std::cerr << "The graphics driver declined the requested vsync setting.\n";
    lua_pop(lua, 5);
    lua_pushvalue(lua, start);
    checkLua(lua, lua_pcall(lua, 0, 0, handler), "Start");

    while (window.isOpen() && EventBus::PollEvents()) {
        if (!window.isOpen()) break;
        bindings.beginFrame();
        lua_pushvalue(lua, update);
        lua_pushnumber(lua, Engine::GetDeltaTime());
        checkLua(lua, lua_pcall(lua, 1, 0, handler), "Update");
        if (!bindings.present()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
}

int wmain(int argc, wchar_t** argv)
{
    try {
        if (argc > 2) throw std::invalid_argument("Usage: Launcher.exe [project-directory]");
        run(argc == 2 ? fs::absolute(argv[1]) : applicationDirectory());
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Game launcher: " << error.what() << '\n';
        return 1;
    }
}
