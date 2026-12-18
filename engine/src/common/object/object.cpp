#include "object.hpp"

extern "C"
{
#include "lua_compat.hpp"
}

static int gNextId = 1;

OnyxObject* check_object(lua_State* L, int index) {
    return (OnyxObject*)luaL_checkudata(L, index, "OnyxObject");
}

OnyxObject* push_object(lua_State* L) {
    OnyxObject* obj = (OnyxObject*)lua_newuserdata(L, sizeof(OnyxObject));

    obj->id = gNextId++;
    obj->alive = true;

    luaL_getmetatable(L, "OnyxObject");
    lua_setmetatable(L, -2);

    return obj;
}

static int l_object_gc(lua_State* L) {
    OnyxObject* obj = check_object(L, 1);
    obj->alive = false;

    return 0;
}

static int l_object_destroy(lua_State* L) {
    OnyxObject* obj = check_object(L, 1);
    obj->alive = false;

    return 0;
}

static int l_object_getId(lua_State* L) {
    OnyxObject* obj = check_object(L, 1);
    lua_pushinteger(L, obj->id);
    return 1;
}

static const luaL_Reg objectMeta[] = {
    { "__gc", l_object_gc },
    { NULL, NULL }
};

static const luaL_Reg objectMethods[] = {
    { "destroy", l_object_destroy },
    { "getId", l_object_getId },
    { NULL, NULL }
};

void register_object(lua_State* L) {
    luaL_newmetatable(L, "OnyxObject");

    luaL_setfuncs(L, objectMeta, 0);

    lua_newtable(L);
    luaL_setfuncs(L, objectMethods, 0);
    lua_setfield(L, -2, "__index");

    lua_pop(L, 1);
}
