#pragma once

#include <cmath>
#include <limits>

extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#if LUA_VERSION_NUM < 502
inline int lua_absindex(lua_State* L, int index) {
    return index > 0 || index <= LUA_REGISTRYINDEX
        ? index
        : lua_gettop(L) + index + 1;
}

#define lua_rawlen(L, index) lua_objlen((L), (index))

inline int lua_isinteger(lua_State* L, int index) {
    if (lua_type(L, index) != LUA_TNUMBER) {
        return 0;
    }

    const long double value = static_cast<long double>(lua_tonumber(L, index));
    return std::isfinite(value) &&
        std::trunc(value) == value &&
        value >= static_cast<long double>(std::numeric_limits<lua_Integer>::min()) &&
        value <= static_cast<long double>(std::numeric_limits<lua_Integer>::max());
}

inline const char* luaL_tolstring(lua_State* L, int index, size_t* length) {
    if (luaL_callmeta(L, index, "__tostring")) {
        if (lua_type(L, -1) != LUA_TSTRING) {
            luaL_error(L, "'__tostring' must return a string");
            return nullptr;
        }
    }
    else {
        switch (lua_type(L, index)) {
        case LUA_TSTRING:
        case LUA_TNUMBER:
            lua_pushvalue(L, index);
            break;
        case LUA_TBOOLEAN:
            lua_pushstring(L, lua_toboolean(L, index) ? "true" : "false");
            break;
        case LUA_TNIL:
            lua_pushliteral(L, "nil");
            break;
        default:
            lua_pushfstring(L, "%s: %p", luaL_typename(L, index),
                lua_topointer(L, index));
            break;
        }
    }

    return lua_tolstring(L, -1, length);
}
#endif
