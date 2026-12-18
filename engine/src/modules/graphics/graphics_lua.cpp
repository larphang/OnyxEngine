#include "graphics.hpp"

#include <algorithm>
#include <string>

extern "C"
{
#include "lua_compat.hpp"
}

#include "graphics_objects.hpp"
#include "graphics_shader.hpp"

namespace {

GraphicsColor drawColor;

uint8_t channel(lua_State* L, int index, float fallback) {
    const lua_Number value = luaL_optnumber(L, index, fallback);
    luaL_argcheck(L, value >= 0.0 && value <= 1.0, index,
        "color channels must be between zero and one");
    return static_cast<uint8_t>(value * 255.0);
}

int l_set_color(lua_State* L) {
    drawColor.r = channel(L, 1, 1.0f);
    drawColor.g = channel(L, 2, 1.0f);
    drawColor.b = channel(L, 3, 1.0f);
    drawColor.a = channel(L, 4, 1.0f);
    graphics_set_color(drawColor);
    return 0;
}

int l_rectangle(lua_State* L) {
    const char* mode = luaL_checkstring(L, 1);
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float width = static_cast<float>(luaL_checknumber(L, 4));
    const float height = static_cast<float>(luaL_checknumber(L, 5));
    luaL_argcheck(L, width >= 0.0f && height >= 0.0f, 4,
        "rectangle dimensions cannot be negative");

    bool outline = false;
    if (std::string(mode) == "line" || std::string(mode) == "outline") {
        outline = true;
    }
    else if (std::string(mode) != "fill") {
        return luaL_argerror(L, 1, "mode must be 'fill' or 'line'");
    }
    if (!graphics_draw_rectangle(x, y, width, height, drawColor, outline)) {
        return luaL_error(L, "could not draw rectangle: graphics frame is not active");
    }
    return 0;
}

int l_rect(lua_State* L) {
    lua_pushliteral(L, "fill");
    lua_insert(L, 1);
    return l_rectangle(L);
}

int l_circle(lua_State* L) {
    const char* mode = luaL_checkstring(L, 1);
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float radius = static_cast<float>(luaL_checknumber(L, 4));
    luaL_argcheck(L, radius >= 0.0f, 4, "circle radius cannot be negative");
    const bool outline = std::string(mode) == "line" || std::string(mode) == "outline";
    if (!outline && std::string(mode) != "fill") {
        return luaL_argerror(L, 1, "mode must be 'fill' or 'line'");
    }
    if (!graphics_draw_circle(x, y, radius, drawColor, outline)) {
        return luaL_error(L, "could not draw circle: graphics frame is not active");
    }
    return 0;
}

int l_set_global_padding(lua_State* L) {
    const float padding = static_cast<float>(luaL_checknumber(L, 1));
    luaL_argcheck(L, padding >= 0.0f, 1, "padding cannot be negative");
    graphics_set_global_padding(padding);
    return 0;
}

int l_get_screen_width(lua_State* L) {
    lua_pushinteger(L, graphics_screen_width());
    return 1;
}

int l_get_screen_height(lua_State* L) {
    lua_pushinteger(L, graphics_screen_height());
    return 1;
}

int l_get_screen_center_x(lua_State* L) {
    lua_pushnumber(L, graphics_screen_width() * 0.5);
    return 1;
}

int l_get_screen_center_y(lua_State* L) {
    lua_pushnumber(L, graphics_screen_height() * 0.5);
    return 1;
}

int l_graphics_translate(lua_State* L) {
    graphics_transform_translate(
        static_cast<float>(luaL_checknumber(L, 1)),
        static_cast<float>(luaL_optnumber(L, 2, 0.0)));
    return 0;
}

int l_graphics_scale(lua_State* L) {
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    graphics_transform_scale(x, static_cast<float>(luaL_optnumber(L, 2, x)));
    return 0;
}

int l_graphics_rotate(lua_State* L) {
    graphics_transform_rotate(static_cast<float>(luaL_checknumber(L, 1)));
    return 0;
}

int l_graphics_push(lua_State*) {
    graphics_transform_push();
    return 0;
}

int l_graphics_pop(lua_State* L) {
    if (!graphics_transform_pop()) {
        return luaL_error(L, "onyx.graphics.pop called without a matching push");
    }
    return 0;
}

int l_graphics_origin(lua_State*) {
    graphics_transform_reset();
    return 0;
}

const luaL_Reg graphicsFunctions[] = {
    { "rectangle", l_rectangle },
    { "rect", l_rect },
    { "circle", l_circle },
    { "setColor", l_set_color },
    { "translate", l_graphics_translate },
    { "scale", l_graphics_scale },
    { "rotate", l_graphics_rotate },
    { "push", l_graphics_push },
    { "pop", l_graphics_pop },
    { "origin", l_graphics_origin },
    { "getWidth", l_get_screen_width },
    { "getHeight", l_get_screen_height },
    { "setGlobalPadding", l_set_global_padding },
    { "getScreenWidth", l_get_screen_width },
    { "getScreenHeight", l_get_screen_height },
    { "getScreenCenterX", l_get_screen_center_x },
    { "getScreenCenterY", l_get_screen_center_y },
    { nullptr, nullptr } };

} // namespace

void register_graphics(lua_State* L) {
    register_graphics_shaders(L);

    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, graphicsFunctions, 0);
    lua_setfield(L, -2, "graphics");
    lua_pop(L, 1);
    register_graphics_objects(L);
}
