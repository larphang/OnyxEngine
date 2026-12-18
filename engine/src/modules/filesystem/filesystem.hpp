#pragma once

#include <filesystem>
#include <string>

extern "C"
{
#include "lua_compat.hpp"
}

void register_filesystem(lua_State* L);
void filesystem_set_root(const std::filesystem::path& root);
bool filesystem_set_identity(const std::string& identity, std::string& error);
bool filesystem_get_save_directory(std::filesystem::path& path, std::string& error);
