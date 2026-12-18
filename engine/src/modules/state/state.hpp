#pragma once

extern "C" {
#include "lua_compat.hpp"
}

void register_state(lua_State* L);
void dispatch_state_callback(lua_State* L, const char* method);
void dispatch_state_callback(lua_State* L, const char* method, float deltaTime);
void dispatch_state_callback(lua_State* L, const char* method, const char* argument);
