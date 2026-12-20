#include "bindingValues.hpp"

#include <cmath>
#include <initializer_list>
#include <stdexcept>

namespace LuaBinding {
// Read plain tables without invoking Lua metamethods across C++ stack frames.
float number(lua_State* lua, int index)
{
    const float value = static_cast<float>(lua_tonumber(lua, index));
    if (lua_type(lua, index) != LUA_TNUMBER || !std::isfinite(value))
        throw std::invalid_argument("Expected a finite number");
    return value;
}

lua_Integer integer(lua_State* lua, int index)
{
    if (!lua_isinteger(lua, index)) throw std::invalid_argument("Expected an integer");
    return lua_tointeger(lua, index);
}

std::string text(lua_State* lua, int index)
{
    if (lua_type(lua, index) != LUA_TSTRING) throw std::invalid_argument("Expected a string");
    size_t length = 0;
    const char* value = lua_tolstring(lua, index, &length);
    return std::string(value, length);
}

bool boolean(lua_State* lua, int index)
{
    if (!lua_isboolean(lua, index)) throw std::invalid_argument("Expected a boolean");
    return lua_toboolean(lua, index) != 0;
}

namespace {
float component(lua_State* lua, int index, int field)
{
    lua_rawgeti(lua, index, field);
    const float value = number(lua, -1);
    lua_pop(lua, 1);
    return value;
}

void pushArray(lua_State* lua, std::initializer_list<float> values)
{
    lua_createtable(lua, static_cast<int>(values.size()), 0);
    int index = 1;
    for (float value : values) {
        lua_pushnumber(lua, value);
        lua_rawseti(lua, -2, index++);
    }
}
}

Vector vectorAt(lua_State* lua, int index)
{
    if (!lua_istable(lua, index) || lua_rawlen(lua, index) != 3)
        throw std::invalid_argument("Expected a vector {x, y, z}");
    return {component(lua, index, 1), component(lua, index, 2), component(lua, index, 3)};
}

Vector2 vector2At(lua_State* lua, int index)
{
    if (!lua_istable(lua, index) || lua_rawlen(lua, index) != 2)
        throw std::invalid_argument("Expected a vector {x, y}");
    return {component(lua, index, 1), component(lua, index, 2)};
}

Quaternion quaternionAt(lua_State* lua, int index)
{
    if (!lua_istable(lua, index) || lua_rawlen(lua, index) != 4)
        throw std::invalid_argument("Expected a quaternion {w, x, y, z}");
    return {component(lua, index, 1), component(lua, index, 2),
            component(lua, index, 3), component(lua, index, 4)};
}

void pushVector(lua_State* lua, Vector v) { pushArray(lua, {v.x, v.y, v.z}); }
void pushVector(lua_State* lua, Vector2 v) { pushArray(lua, {v.x, v.y}); }
void pushQuaternion(lua_State* lua, Quaternion q) { pushArray(lua, {q.w, q.x, q.y, q.z}); }

Options::Options(lua_State* lua, int index) : lua_(lua), index_(lua_absindex(lua, index))
{
    if (!lua_istable(lua, index)) throw std::invalid_argument("Expected an options table");
}

bool Options::has(const char* key) const
{
    lua_pushstring(lua_, key);
    const bool present = lua_rawget(lua_, index_) != LUA_TNIL;
    lua_pop(lua_, 1);
    return present;
}

Transform Options::transform(Transform previous) const
{
    if (has("rotation") && has("quaternion"))
        throw std::invalid_argument("Choose either Euler rotation or quaternion");
    if (has("quaternion")) previous.rotation = Math::normalize(get("quaternion", {}, quaternionAt));
    if (has("rotation")) previous.rotation = Math::fromEulerDegrees(vec("rotation"));
    previous.position = vec("position", previous.position);
    previous.scale = vec("scale", previous.scale);
    return previous;
}

Window& current(Bindings& scene)
{
    if (!scene.selected || !scene.selected->isOpen())
        throw std::logic_error("Select an open window in Start or Update");
    return *scene.selected;
}

void installTable(lua_State* lua, const char* name, const luaL_Reg* methods)
{
    lua_newtable(lua);
    luaL_setfuncs(lua, methods, 0);
    lua_setglobal(lua, name);
}
}
