#include "system.hpp"

#include <chrono>
#include <iostream>
#include <limits>
#include <unordered_set>

extern "C" {
#include "lua_compat.hpp"
}

#include "engine.hpp"
#include "version.hpp"

namespace {

const auto startTime = std::chrono::steady_clock::now();
double currentDps = 0.0;
double currentUps = 0.0;

int l_get_time(lua_State* L) {
    const auto now = std::chrono::steady_clock::now();
    lua_pushnumber(L, std::chrono::duration<double>(now - startTime).count());
    return 1;
}

int l_get_dps(lua_State* L) {
    lua_pushnumber(L, currentDps);
    return 1;
}

int l_get_ups(lua_State* L) {
    lua_pushnumber(L, currentUps);
    return 1;
}

int l_get_version(lua_State* L) {
    lua_pushinteger(L, onyx::versionMajor);
    lua_pushinteger(L, onyx::versionMinor);
    lua_pushinteger(L, onyx::versionPatch);
    lua_pushstring(L, onyx::versionCodename);
    return 4;
}

int l_set_ups(lua_State* L) {
    const lua_Integer rate = luaL_checkinteger(L, 1);
    if (rate < 0 || rate > std::numeric_limits<int>::max()) {
        return luaL_argerror(L, 1, "UPS must be between 0 and INT_MAX");
    }
    gEngine.setUpdateRate(static_cast<int>(rate));
    return 0;
}

int l_load_modules(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);

    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, "system");
    lua_newtable(L);

    const size_t count = lua_rawlen(L, 1);
    for (size_t index = 1; index <= count; ++index) {
        lua_rawgeti(L, 1, static_cast<lua_Integer>(index));
        if (!lua_isstring(L, -1)) {
            return luaL_error(L, "module names must be strings");
        }
        lua_rawseti(L, -2, static_cast<lua_Integer>(index));
    }

    lua_setfield(L, -2, "_requestedModules");
    lua_pop(L, 2);
    return 0;
}

int l_add_debug_info(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    luaL_checkany(L, 2);

    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, "system");
    lua_getfield(L, -1, "_debugInfo");
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, name);
    lua_pop(L, 3);
    return 0;
}

int l_quit(lua_State*) {
    gEngine.requestQuit();
    return 0;
}

const luaL_Reg systemFunctions[] = {
    { "loadModules", l_load_modules },
    { "addDebugInfo", l_add_debug_info },
    { nullptr, nullptr }
};

const luaL_Reg timerFunctions[] = {
    { "getTime", l_get_time },
    { "getDPS", l_get_dps },
    { "getUPS", l_get_ups },
    { "setUPS", l_set_ups },
    { "getFPS", l_get_dps },
    { nullptr, nullptr }
};

} // namespace

void register_system(lua_State* L) {
    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, systemFunctions, 0);

    lua_newtable(L);
    lua_setfield(L, -2, "_debugInfo");
    lua_setfield(L, -2, "system");

    lua_newtable(L);
    luaL_setfuncs(L, timerFunctions, 0);
    lua_setfield(L, -2, "timer");

    lua_getfield(L, -1, "system");
    lua_getfield(L, -1, "loadModules");
    lua_setfield(L, -3, "loadModules");
    lua_pop(L, 1);

    lua_pushcfunction(L, l_quit);
    lua_setfield(L, -2, "quit");
    lua_pushcfunction(L, l_quit);
    lua_setfield(L, -2, "exit");
    lua_pushcfunction(L, l_get_version);
    lua_setfield(L, -2, "getVersion");
    lua_pushstring(L, onyx::versionString);
    lua_setfield(L, -2, "_version");
    lua_pop(L, 1);
}

void system_set_rates(double dps, double ups) {
    currentDps = dps;
    currentUps = ups;
}

std::vector<std::string> get_requested_modules(lua_State* L) {
    std::vector<std::string> modules;
    std::unordered_set<std::string> seen;

    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, "system");
    lua_getfield(L, -1, "_requestedModules");
    if (lua_istable(L, -1)) {
        const size_t count = lua_rawlen(L, -1);
        for (size_t index = 1; index <= count; ++index) {
            lua_rawgeti(L, -1, static_cast<lua_Integer>(index));
            const char* name = lua_tostring(L, -1);
            if (name && seen.insert(name).second) {
                modules.emplace_back(name);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 3);
    return modules;
}
