#pragma once

extern "C"
{
#include "lua_compat.hpp"
}

void register_animation(lua_State* L);
void animation_update(lua_State* L, float deltaTime);
void animation_cancel_target(lua_State* L, int targetIndex);
void animation_shutdown(lua_State* L);
