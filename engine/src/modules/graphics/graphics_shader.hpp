#pragma once

#include <bgfx/bgfx.h>

extern "C" {
#include "lua_compat.hpp"
}

void register_graphics_shaders(lua_State* L);
bgfx::ProgramHandle graphics_shader_program(lua_State* L, int index);
