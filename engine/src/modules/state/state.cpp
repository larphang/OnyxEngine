#include "state.hpp"

#include <iostream>
#include <string>

extern "C" {
#include "lua_compat.hpp"
}

namespace {

unsigned int nextStateId = 1;
bool stateRegistered = false;

int push_state_module(lua_State* L) {
    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, "state");
    lua_remove(L, -2);
    return lua_gettop(L);
}

bool invoke_method(lua_State* L, int stateIndex, const char* method,
    int argumentIndex, bool reportError) {
    stateIndex = lua_absindex(L, stateIndex);
    lua_getfield(L, stateIndex, method);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return true;
    }

    lua_pushvalue(L, stateIndex);
    int arguments = 1;
    if (argumentIndex != 0) {
        lua_pushvalue(L, argumentIndex);
        ++arguments;
    }

    if (lua_pcall(L, arguments, 0, 0) == LUA_OK) {
        return true;
    }

    if (reportError) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx.state] " << method << " callback failed: "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 1);
        return false;
    }
    return false;
}

int l_state_add(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);

    std::string name;
    if (!lua_isnoneornil(L, 2)) {
        name = luaL_checkstring(L, 2);
    }
    else {
        lua_getfield(L, 1, "name");
        if (lua_isstring(L, -1)) {
            name = lua_tostring(L, -1);
        }
        lua_pop(L, 1);
        if (name.empty()) {
            name = "State" + std::to_string(nextStateId++);
        }
    }
    luaL_argcheck(L, !name.empty(), 2, "state name cannot be empty");

    push_state_module(L);
    const int moduleIndex = lua_gettop(L);
    lua_getfield(L, moduleIndex, "states");
    lua_pushvalue(L, 1);
    lua_setfield(L, -2, name.c_str());
    lua_pop(L, 2);
    lua_pushstring(L, name.c_str());
    return 1;
}

int l_state_switch(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    push_state_module(L);
    const int moduleIndex = lua_gettop(L);

    lua_getfield(L, moduleIndex, "states");
    lua_getfield(L, -1, name);
    if (!lua_istable(L, -1)) {
        return luaL_error(L, "state '%s' has not been added", name);
    }
    const int nextStateIndex = lua_gettop(L);

    lua_getfield(L, moduleIndex, "_current");
    if (lua_istable(L, -1)) {
        const int currentStateIndex = lua_gettop(L);
        if (!invoke_method(L, currentStateIndex, "exit", 0, false)) {
            return lua_error(L);
        }
    }
    lua_pop(L, 1);

    lua_pushvalue(L, nextStateIndex);
    lua_setfield(L, moduleIndex, "_current");
    lua_pushstring(L, name);
    lua_setfield(L, moduleIndex, "_currentName");

    if (!invoke_method(L, nextStateIndex, "enter", 0, false)) {
        return lua_error(L);
    }

    return 0;
}

int l_state_get_current(lua_State* L) {
    push_state_module(L);
    lua_getfield(L, -1, "_currentName");
    return 1;
}

const luaL_Reg stateFunctions[] = {
    { "add", l_state_add },
    { "switch", l_state_switch },
    { "getCurrent", l_state_get_current },
    { nullptr, nullptr }
};

void dispatch_state(lua_State* L, const char* method, int argumentIndex) {
    if (!stateRegistered) return;
    const int base = lua_gettop(L);
    push_state_module(L);
    if (!lua_istable(L, -1)) {
        lua_settop(L, base);
        return;
    }
    lua_getfield(L, -1, "_current");
    if (lua_istable(L, -1)) {
        invoke_method(L, -1, method, argumentIndex, true);
    }
    lua_settop(L, base);
}

} // namespace

void register_state(lua_State* L) {
    stateRegistered = true;
    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, stateFunctions, 0);
    lua_newtable(L);
    lua_setfield(L, -2, "states");
    lua_setfield(L, -2, "state");
    lua_pop(L, 1);
}

void dispatch_state_callback(lua_State* L, const char* method, float deltaTime) {
    const int base = lua_gettop(L);
    lua_pushnumber(L, deltaTime);
    dispatch_state(L, method, lua_gettop(L));
    lua_settop(L, base);
}

void dispatch_state_callback(lua_State* L, const char* method) {
    dispatch_state(L, method, 0);
}

void dispatch_state_callback(lua_State* L, const char* method, const char* argument) {
    const int base = lua_gettop(L);
    lua_pushstring(L, argument);
    dispatch_state(L, method, lua_gettop(L));
    lua_settop(L, base);
}
