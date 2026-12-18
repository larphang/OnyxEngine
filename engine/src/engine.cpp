#include "engine.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>

#include "modules/animation/animation.hpp"
#include "modules/audio/audio.hpp"
#include "modules/filesystem/filesystem.hpp"
#include "modules/graphics/graphics.hpp"
#include "modules/input/input.hpp"
#include "modules/math/math.hpp"
#include "modules/state/state.hpp"
#include "modules/system/system.hpp"

Engine gEngine;

namespace {

bool run_file(lua_State* L, const std::filesystem::path& path) {
    const std::string filename = path.string();
    if (luaL_loadfile(L, filename.c_str()) != LUA_OK ||
        lua_pcall(L, 0, 0, 0) != LUA_OK) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx] " << filename << ": "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 1);
        return false;
    }
    return true;
}

bool read_config_string(lua_State* L, int configIndex, const char* field,
    std::string& value) {
    lua_getfield(L, configIndex, field);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_isstring(L, -1)) {
        std::cerr << "[onyx] config field '" << field << "' must be a string\n";
        lua_pop(L, 1);
        return false;
    }
    value = lua_tostring(L, -1);
    lua_pop(L, 1);
    return true;
}

bool read_config_integer(lua_State* L, int configIndex, const char* field, int& value) {
    lua_getfield(L, configIndex, field);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_isinteger(L, -1)) {
        std::cerr << "[onyx] config field '" << field << "' must be an integer\n";
        lua_pop(L, 1);
        return false;
    }
    const lua_Integer parsed = lua_tointeger(L, -1);
    lua_pop(L, 1);
    if (parsed < 1 || parsed > 16384) {
        std::cerr << "[onyx] config field '" << field << "' must be between 1 and 16384\n";
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

bool read_config_boolean(lua_State* L, int configIndex, const char* field, bool& value) {
    lua_getfield(L, configIndex, field);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_isboolean(L, -1)) {
        std::cerr << "[onyx] config field '" << field << "' must be a boolean\n";
        lua_pop(L, 1);
        return false;
    }
    value = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return true;
}

bool read_config_ups(lua_State* L, int configIndex, int& value) {
    lua_getfield(L, configIndex, "ups");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_isinteger(L, -1)) {
        std::cerr << "[onyx] config field 'ups' must be a non-negative integer\n";
        lua_pop(L, 1);
        return false;
    }
    const lua_Integer parsed = lua_tointeger(L, -1);
    lua_pop(L, 1);
    if (parsed < 0 || parsed > std::numeric_limits<int>::max()) {
        std::cerr << "[onyx] config field 'ups' must be between 0 and "
            << std::numeric_limits<int>::max() << "\n";
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

bool read_config_scale_mode(lua_State* L, int configIndex, GraphicsScaleMode& value) {
    lua_getfield(L, configIndex, "scaleMode");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (lua_type(L, -1) != LUA_TSTRING) {
        std::cerr << "[onyx] config field 'scaleMode' must be 'stretch', "
            "'letterbox', 'none', or 'window'\n";
        lua_pop(L, 1);
        return false;
    }

    const std::string scaleMode = lua_tostring(L, -1);
    lua_pop(L, 1);
    if (scaleMode == "stretch") {
        value = GraphicsScaleMode::Stretch;
    }
    else if (scaleMode == "letterbox") {
        value = GraphicsScaleMode::Letterbox;
    }
    else if (scaleMode == "none") {
        value = GraphicsScaleMode::None;
    }
    else if (scaleMode == "window") {
        value = GraphicsScaleMode::Window;
    }
    else {
        std::cerr << "[onyx] config field 'scaleMode' must be 'stretch', "
            "'letterbox', 'none', or 'window'\n";
        return false;
    }
    return true;
}

bool read_game_config(lua_State* L, GraphicsConfig& config) {
    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, "system");
    lua_getfield(L, -1, "config");
    if (!lua_isfunction(L, -1)) {
        std::cerr << "[onyx] expected onyx.system.config() in game/config.lua\n";
        lua_pop(L, 3);
        return false;
    }

    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx] onyx.system.config failed: "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 3);
        return false;
    }
    if (!lua_istable(L, -1)) {
        std::cerr << "[onyx] onyx.system.config() must return a table\n";
        lua_pop(L, 3);
        return false;
    }

    const int configIndex = lua_gettop(L);
    const bool valid =
        read_config_string(L, configIndex, "title", config.title) &&
        read_config_integer(L, configIndex, "width", config.width) &&
        read_config_integer(L, configIndex, "height", config.height) &&
        read_config_boolean(L, configIndex, "fullscreen", config.fullscreen) &&
        read_config_boolean(L, configIndex, "vsync", config.vsync) &&
        read_config_ups(L, configIndex, config.ups) &&
        read_config_scale_mode(L, configIndex, config.scaleMode) &&
        read_config_boolean(L, configIndex, "debug", config.debug) &&
        read_config_string(L, configIndex, "renderer", config.renderer) &&
        read_config_string(L, configIndex, "identity", config.identity);
    lua_pop(L, 3);
    return valid;
}

void add_game_lua_paths(lua_State* L, const std::filesystem::path& root) {
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "path");
    const char* original = lua_tostring(L, -1);
    const std::string prefix = (root / "?.lua").generic_string() + ";" +
        (root / "?" / "init.lua").generic_string() + ";";
    lua_pushfstring(L, "%s%s", prefix.c_str(), original ? original : "");
    lua_setfield(L, -3, "path");
    lua_pop(L, 2);
}

bool initialize_modules(lua_State* L, const std::vector<std::string>& requested,
    const GraphicsConfig& config, bool& graphicsInitialized,
    bool& audioInitialized, bool& animationInitialized) {
    std::vector<std::string> modules = requested;
    if (modules.empty()) {
        modules = { "graphics", "input", "state", "animation", "math",
                    "audio", "filesystem" };
    }

    for (const std::string& module : modules) {
        if (module == "graphics") {
            register_graphics(L);
            if (!init_graphics(config)) return false;
            graphicsInitialized = true;
        }
        else if (module == "input") {
            register_input(L);
        }
        else if (module == "state") {
            register_state(L);
        }
        else if (module == "animation") {
            register_animation(L);
            animationInitialized = true;
        }
        else if (module == "math") {
            register_math(L);
        }
        else if (module == "audio") {
            if (!register_audio(L)) {
                const char* error = lua_tostring(L, -1);
                std::cerr << "[onyx.audio] " << (error ? error : "initialization failed") << "\n";
                lua_pop(L, 1);
                return false;
            }
            audioInitialized = true;
        }
        else if (module == "filesystem") {
            register_filesystem(L);
        }
        else {
            std::cerr << "[onyx] unknown module '" << module << "'\n";
            return false;
        }
    }
    return true;
}

} // namespace

bool Engine::init(const std::filesystem::path& gameFolder) {
    running = true;
    L = luaL_newstate();
    if (!L) {
        std::cerr << "[onyx] could not create Lua state\n";
        return false;
    }
    luaL_openlibs(L);

    lua_newtable(L);
    lua_setglobal(L, "onyx");
    register_system(L);

    gamePath = std::filesystem::absolute(gameFolder);
    std::error_code error;
    const std::filesystem::path mainFile = gamePath / "main.lua";
    if (!std::filesystem::is_regular_file(mainFile, error)) {
        std::cerr << "[onyx] game folder does not contain main.lua: "
            << gamePath.string() << "\n";
        return false;
    }
    filesystem_set_root(gamePath);
    graphics_set_asset_root(gamePath);
    add_game_lua_paths(L, gamePath);

    const std::filesystem::path configFile = gamePath / "config.lua";
    const bool hasConfig = std::filesystem::exists(configFile, error);
    if (error) {
        std::cerr << "[onyx] could not inspect config.lua: " << error.message() << "\n";
        return false;
    }
    if (hasConfig) {
        if (!std::filesystem::is_regular_file(configFile, error)) {
            std::cerr << "[onyx] config.lua is not a regular file: "
                << configFile.string() << "\n";
            return false;
        }
        if (!run_file(L, configFile)) return false;
    }

    GraphicsConfig config;
    if (hasConfig && !read_game_config(L, config)) return false;
    updateRate = config.ups;
    std::string identityError;
    if (!filesystem_set_identity(config.identity, identityError)) {
        std::cerr << "[onyx] invalid game identity: " << identityError << "\n";
        return false;
    }
    if (!initialize_modules(
        L,
        get_requested_modules(L),
        config,
        graphicsInitialized,
        audioInitialized,
        animationInitialized)) {
        return false;
    }

    if (!run_file(L, gamePath / "main.lua")) return false;
    created = true;
    return callOnyx("create");
}

bool Engine::callOnyx(const char* name, int args) {
    if (!L) return false;
    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, name);
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (lua_pcall(L, args, 0, 0) != LUA_OK) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx] callback '" << name << "' failed: "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 1);
        return false;
    }
    return true;
}

bool Engine::callOnyxWithNumber(const char* name, double value) {
    if (!L) return false;
    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, name);
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    lua_pushnumber(L, value);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx] callback '" << name << "' failed: "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 1);
        return false;
    }
    return true;
}

bool Engine::callOnyxWithString(const char* name, const char* value) {
    if (!L) return false;
    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, name);
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    lua_pushstring(L, value);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx] callback '" << name << "' failed: "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 1);
        return false;
    }
    return true;
}

void Engine::run() {
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    auto lastUpdate = start;
    auto lastDraw = start;
    auto nextUpdate = start;
    auto nextDraw = start;
    auto statsStart = start;
    int activeUpdateRate = updateRate;
    unsigned int drawCount = 0;
    unsigned int updateCount = 0;
    double dps = 0.0;
    double ups = 0.0;
    if (activeUpdateRate > 0) {
        nextUpdate += std::chrono::duration_cast<clock::duration>(
            std::chrono::duration<double>(1.0 / activeUpdateRate));
    }

    while (running) {
        if (graphicsInitialized) graphics_pump_events(L);
        if (!running) break;

        const auto now = clock::now();
        if (updateRate != activeUpdateRate) {
            activeUpdateRate = updateRate;
            nextUpdate = activeUpdateRate > 0
                ? now + std::chrono::duration_cast<clock::duration>(
                    std::chrono::duration<double>(1.0 / activeUpdateRate))
                : now;
        }
        if (activeUpdateRate == 0 || now >= nextUpdate) {
            const double updateDelta =
                std::chrono::duration<double>(now - lastUpdate).count();
            if (animationInitialized) {
                animation_update(L, static_cast<float>(updateDelta));
            }
            callOnyxWithNumber("update", updateDelta);
            dispatch_state_callback(L, "update", static_cast<float>(updateDelta));
            lastUpdate = now;
            ++updateCount;
            if (activeUpdateRate > 0) {
                const auto updateInterval = std::chrono::duration_cast<clock::duration>(
                    std::chrono::duration<double>(1.0 / activeUpdateRate));
                nextUpdate += updateInterval;
                const auto updateFinished = clock::now();
                if (nextUpdate <= updateFinished) {
                    const auto overdue = updateFinished - nextUpdate;
                    nextUpdate += updateInterval * (overdue / updateInterval + 1);
                }
            }
        }

        if (!running) break;
        const auto drawNow = clock::now();
        if (!graphicsInitialized || drawNow >= nextDraw) {
            if (graphicsInitialized) graphics_begin_frame();
            const double drawDelta =
                std::chrono::duration<double>(drawNow - lastDraw).count();
            callOnyxWithNumber("draw", drawDelta);
            dispatch_state_callback(L, "draw", static_cast<float>(drawDelta));
            lastDraw = drawNow;
            ++drawCount;

            if (graphicsInitialized) {
                graphics_end_frame(L, dps, ups, lua_gc(L, LUA_GCCOUNT, 0));
                const double refreshRate = graphics_get_refresh_rate();
                nextDraw = refreshRate > 0.0
                    ? drawNow + std::chrono::duration_cast<clock::duration>(
                        std::chrono::duration<double>(1.0 / refreshRate))
                    : drawNow;
            }
        }

        if (!graphicsInitialized) {
            if (activeUpdateRate > 0) {
                const auto remaining = nextUpdate - clock::now();
                if (remaining > clock::duration::zero()) {
                    const auto nanoseconds =
                        std::chrono::duration_cast<std::chrono::nanoseconds>(
                            remaining).count();
                    SDL_DelayPrecise(static_cast<Uint64>(nanoseconds));
                }
            }
            else {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        else if (activeUpdateRate > 0) {
            const auto nextWake = std::min(nextUpdate, nextDraw);
            const auto currentTime = clock::now();
            if (nextWake > currentTime) {
                const auto nanoseconds =
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        nextWake - currentTime).count();
                SDL_DelayPrecise(static_cast<Uint64>(nanoseconds));
            }
        }

        const auto statsNow = clock::now();
        const double statsTime =
            std::chrono::duration<double>(statsNow - statsStart).count();
        if (statsTime >= 1.0) {
            dps = drawCount / statsTime;
            ups = updateCount / statsTime;
            system_set_rates(dps, ups);
            drawCount = 0;
            updateCount = 0;
            statsStart = statsNow;
        }
    }
}

void Engine::shutdown() {
    if (!L) return;

    if (created) {
        callOnyx("quit");
        dispatch_state_callback(L, "exit");
    }
    if (animationInitialized) {
        animation_shutdown(L);
        animationInitialized = false;
    }
    if (audioInitialized) {
        shutdown_audio();
        audioInitialized = false;
    }
    lua_close(L);
    L = nullptr;
    created = false;
    if (graphicsInitialized) {
        shutdown_graphics();
        graphicsInitialized = false;
    }
}

void Engine::requestQuit() {
    running = false;
}

void Engine::setUpdateRate(int rate) {
    updateRate = rate;
}
