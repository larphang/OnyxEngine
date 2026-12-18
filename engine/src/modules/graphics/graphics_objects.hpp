#pragma once

#include <cstdint>

extern "C" {
#include "lua_compat.hpp"
}

void register_graphics_objects(lua_State* L);
void graphics_objects_process_frame(uint32_t frameNumber);
void graphics_objects_shutdown();
