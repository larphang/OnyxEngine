#pragma once

extern "C"
{
#include <lua.h>
}

bool register_audio(lua_State* L);
void shutdown_audio();
