#pragma once

extern "C" {
#include <lua.h>
}

struct OnyxObject {
    int id;
    bool alive;
};

void register_object(lua_State* L);

OnyxObject* check_object(lua_State* L, int index);
OnyxObject* push_object(lua_State* L);
