#pragma once

#include <string>
#include <vector>

extern "C" {
#include "lua_compat.hpp"
}

void register_system(lua_State* L);
void system_set_rates(double dps, double ups);
std::vector<std::string> get_requested_modules(lua_State* L);
