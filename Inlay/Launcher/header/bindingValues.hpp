#pragma once

#include "bindings.hpp"

#include <exception>
#include <string>

namespace LuaBinding {
float number(lua_State* lua, int index);
lua_Integer integer(lua_State* lua, int index);
bool boolean(lua_State* lua, int index = 1);
std::string text(lua_State* lua, int index);
Vector vectorAt(lua_State* lua, int index);
Vector2 vector2At(lua_State* lua, int index);
Quaternion quaternionAt(lua_State* lua, int index);
void pushVector(lua_State* lua, Vector value);
void pushVector(lua_State* lua, Vector2 value);
void pushQuaternion(lua_State* lua, Quaternion value);

/** @brief Read a plain options table while it remains on the current Lua call stack. */
class Options {
public:
    Options(lua_State* lua, int index);
    bool has(const char* key) const;

    template<class T>
    T get(const char* key, T fallback, T (*read)(lua_State*, int)) const
    {
        lua_pushstring(lua_, key);
        lua_rawget(lua_, index_);
        if (!lua_isnil(lua_, -1)) fallback = read(lua_, -1);
        lua_pop(lua_, 1);
        return fallback;
    }

    float scalar(const char* key, float fallback) const { return get(key, fallback, number); }
    Vector vec(const char* key, Vector fallback = {}) const { return get(key, fallback, vectorAt); }
    std::string name(const char* key, const std::string& fallback = {}) const
    {
        return get(key, fallback, text);
    }
    bool flag(const char* key, bool fallback) const { return get(key, fallback, boolean); }

    Transform transform(Transform previous = {}) const;

private:
    lua_State* lua_;
    int index_;
};

Window& current(Bindings& scene);
void installTable(lua_State* lua, const char* name, const luaL_Reg* methods);
void installEngine(lua_State* lua);

// Catch native errors before raising a Lua error, so C++ temporaries unwind normally.
using Operation = int (*)(lua_State*, Bindings&);
template<Operation operation>
int invoke(lua_State* lua)
{
    try {
        return operation(lua, **static_cast<Bindings**>(lua_getextraspace(lua)));
    } catch (const std::exception& error) {
        lua_pushstring(lua, error.what());
    }
    return lua_error(lua);
}
}
