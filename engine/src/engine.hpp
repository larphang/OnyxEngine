#pragma once

#include <filesystem>

extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

class Engine {
public:
    bool init(const std::filesystem::path& gameFolder = "game");
    void run();
    void shutdown();
    bool callOnyx(const char* name, int args = 0);
    bool callOnyxWithNumber(const char* name, double value);
    bool callOnyxWithString(const char* name, const char* value);

    void setUpdateRate(int rate);
    void requestQuit();

    bool running = true;

private:
    lua_State* L = nullptr;
    std::filesystem::path gamePath;
    bool graphicsInitialized = false;
    bool audioInitialized = false;
    bool animationInitialized = false;
    bool created = false;
    int updateRate = 0;
};

extern Engine gEngine;
