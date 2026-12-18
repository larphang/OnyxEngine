#include "filesystem.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
extern "C"
{
#include "lua_compat.hpp"
}

namespace {

std::filesystem::path gameRoot;
std::string gameIdentity = "OnyxGame";

bool resolve_path(lua_State* L, int index, std::filesystem::path& result) {
    const char* rawPath = luaL_checkstring(L, index);
    const std::filesystem::path path(rawPath);
    if (path.is_absolute()) {
        luaL_argerror(L, index, "filesystem paths must be relative to the game directory");
        return false;
    }

    const std::filesystem::path normalized = path.lexically_normal();
    if (normalized.empty() || *normalized.begin() == "..") {
        luaL_argerror(L, index, "filesystem path escapes the game directory");
        return false;
    }
    result = gameRoot / normalized;
    return true;
}

int l_exists(lua_State* L) {
    std::filesystem::path path;
    if (!resolve_path(L, 1, path))
        return 0;
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error)
        return luaL_error(L, "could not check path: %s", error.message().c_str());
    lua_pushboolean(L, exists);
    return 1;
}

int l_read(lua_State* L) {
    std::filesystem::path path;
    if (!resolve_path(L, 1, path))
        return 0;
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return luaL_error(L, "could not open '%s' for reading", path.string().c_str());
    const std::string contents{
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>() };
    if (file.bad())
        return luaL_error(L, "could not read '%s'", path.string().c_str());
    lua_pushlstring(L, contents.data(), contents.size());
    return 1;
}

int l_write(lua_State* L) {
    std::filesystem::path path;
    if (!resolve_path(L, 1, path))
        return 0;
    size_t length = 0;
    const char* contents = luaL_checklstring(L, 2, &length);
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error)
        return luaL_error(L, "could not create parent directory: %s", error.message().c_str());

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
        return luaL_error(L, "could not open '%s' for writing", path.string().c_str());
    file.write(contents, static_cast<std::streamsize>(length));
    if (!file)
        return luaL_error(L, "could not write '%s'", path.string().c_str());
    lua_pushboolean(L, true);
    return 1;
}

int l_get_directory_items(lua_State* L) {
    std::filesystem::path path;
    if (!resolve_path(L, 1, path))
        return 0;
    std::error_code error;
    if (!std::filesystem::is_directory(path, error)) {
        return luaL_error(L, "'%s' is not a readable directory", path.string().c_str());
    }

    std::vector<std::string> items;
    for (const auto& entry : std::filesystem::directory_iterator(path, error)) {
        if (error)
            return luaL_error(L, "could not list directory: %s", error.message().c_str());
        items.push_back(entry.path().filename().string());
    }
    if (error)
        return luaL_error(L, "could not list directory: %s", error.message().c_str());
    std::sort(items.begin(), items.end());

    lua_createtable(L, static_cast<int>(items.size()), 0);
    for (size_t index = 0; index < items.size(); ++index) {
        lua_pushlstring(L, items[index].data(), items[index].size());
        lua_rawseti(L, -2, static_cast<lua_Integer>(index + 1));
    }
    return 1;
}

int l_create_directory(lua_State* L) {
    std::filesystem::path path;
    if (!resolve_path(L, 1, path))
        return 0;
    std::error_code error;
    std::filesystem::create_directories(path, error);
    if (error)
        return luaL_error(L, "could not create directory: %s", error.message().c_str());
    lua_pushboolean(L, true);
    return 1;
}

int l_get_save_directory(lua_State* L) {
    std::filesystem::path path;
    std::string error;
    if (!filesystem_get_save_directory(path, error)) {
        return luaL_error(L, "could not get save directory: %s", error.c_str());
    }
    const std::string value = path.string();
    lua_pushlstring(L, value.data(), value.size());
    return 1;
}

int l_get_info(lua_State* L) {
    std::filesystem::path path;
    if (!resolve_path(L, 1, path))
        return 0;
    std::error_code error;
    const auto status = std::filesystem::status(path, error);
    if (error) {
        if (error == std::errc::no_such_file_or_directory) {
            lua_pushnil(L);
            return 1;
        }
        return luaL_error(L, "could not get file information: %s", error.message().c_str());
    }

    lua_createtable(L, 0, 3);
    lua_pushstring(L, std::filesystem::is_directory(status) ? "directory" : "file");
    lua_setfield(L, -2, "type");
    if (std::filesystem::is_regular_file(status)) {
        const auto size = std::filesystem::file_size(path, error);
        if (error)
            return luaL_error(L, "could not get file size: %s", error.message().c_str());
        lua_pushinteger(L, static_cast<lua_Integer>(size));
        lua_setfield(L, -2, "size");
    }
    return 1;
}

const luaL_Reg filesystemFunctions[] = {
    { "exists", l_exists },
    { "read", l_read },
    { "write", l_write },
    { "getDirectoryItems", l_get_directory_items },
    { "createDirectory", l_create_directory },
    { "getSaveDirectory", l_get_save_directory },
    { "getInfo", l_get_info },
    { nullptr, nullptr } };

} // namespace

void register_filesystem(lua_State* L) {
    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, filesystemFunctions, 0);
    lua_setfield(L, -2, "filesystem");
    lua_pop(L, 1);
}

void filesystem_set_root(const std::filesystem::path& root) {
    gameRoot = root;
}

bool filesystem_set_identity(const std::string& identity, std::string& error) {
    const bool valid = !identity.empty() && identity != "." && identity != ".." && std::all_of(identity.begin(), identity.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '.' || ch == '_' || ch == '-'; });
    if (!valid) {
        error = "identity must contain only letters, numbers, dots, underscores, or hyphens";
        return false;
    }
    gameIdentity = identity;
    return true;
}

bool filesystem_get_save_directory(std::filesystem::path& path, std::string& error) {
    const char* saveDirectory = SDL_GetPrefPath("OnyxEngine", gameIdentity.c_str());
    if (!saveDirectory) {
        error = SDL_GetError();
        return false;
    }
    path = std::filesystem::u8path(saveDirectory);
    SDL_free(const_cast<char*>(saveDirectory));
    return true;
}
