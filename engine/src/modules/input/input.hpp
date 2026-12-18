#pragma once

#include <SDL3/SDL.h>

extern "C" {
#include "lua_compat.hpp"
}

void register_input(lua_State* L);
void input_process_event(const SDL_Event& event);
