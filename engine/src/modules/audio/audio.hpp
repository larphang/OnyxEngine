#pragma once

#include "lua_compat.hpp"

bool register_audio(lua_State* L);
void shutdown_audio();
