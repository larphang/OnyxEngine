#include "input.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_set>

extern "C" {
#include "lua_compat.hpp"
}

#include "modules/graphics/graphics.hpp"

namespace {

std::unordered_set<std::string> downKeys;
std::unordered_set<Uint8> downMouseButtons;
float mouseX = 0.0f;
float mouseY = 0.0f;

std::string normalize_key(const char* key) {
    std::string result = key ? key : "";
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
        });
    return result;
}

std::string event_key_name(SDL_Keycode key) {
    if (key == SDLK_SPACE) return "space";
    if (key == SDLK_ESCAPE) return "escape";
    if (key == SDLK_RETURN) return "return";
    if (key == SDLK_BACKSPACE) return "backspace";
    if (key == SDLK_TAB) return "tab";
    return normalize_key(SDL_GetKeyName(key));
}

int l_is_key_down(lua_State* L) {
    const std::string key = normalize_key(luaL_checkstring(L, 1));
    lua_pushboolean(L, downKeys.find(key) != downKeys.end());
    return 1;
}

int l_is_mouse_down(lua_State* L) {
    const lua_Integer button = luaL_checkinteger(L, 1);
    luaL_argcheck(L, button >= 1 && button <= 32, 1, "mouse button must be between 1 and 32");
    lua_pushboolean(L, downMouseButtons.find(static_cast<Uint8>(button)) != downMouseButtons.end());
    return 1;
}

int l_get_mouse_position(lua_State* L) {
    float gameX = 0.0f;
    float gameY = 0.0f;
    graphics_map_window_to_game(mouseX, mouseY, gameX, gameY);
    lua_pushnumber(L, gameX);
    lua_pushnumber(L, gameY);
    return 2;
}

const luaL_Reg inputFunctions[] = {
    { "isKeyDown", l_is_key_down },
    { "isMouseDown", l_is_mouse_down },
    { "getMousePosition", l_get_mouse_position },
    { nullptr, nullptr }
};

} // namespace

void register_input(lua_State* L) {
    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, inputFunctions, 0);
    lua_setfield(L, -2, "input");
    lua_pop(L, 1);
}

void input_process_event(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        downKeys.insert(event_key_name(event.key.key));
        break;
    case SDL_EVENT_KEY_UP:
        downKeys.erase(event_key_name(event.key.key));
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        downMouseButtons.insert(event.button.button);
        mouseX = event.button.x;
        mouseY = event.button.y;
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        downMouseButtons.erase(event.button.button);
        mouseX = event.button.x;
        mouseY = event.button.y;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        mouseX = event.motion.x;
        mouseY = event.motion.y;
        break;
    default:
        break;
    }
}
