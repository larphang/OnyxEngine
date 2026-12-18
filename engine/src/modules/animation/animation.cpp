#include "animation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <list>
#include <string>
#include <vector>

extern "C"
{
#include "lua_compat.hpp"
}

namespace {

struct TweenProperty
{
    std::string name;
    float from;
    float to;
};

struct Tween
{
    int targetRef = LUA_NOREF;
    int easingRef = LUA_NOREF;
    int onCompleteRef = LUA_NOREF;
    std::vector<TweenProperty> properties;
    float duration = 0.0f;
    float elapsed = 0.0f;
    bool loop = false;
    bool yoyo = false;
    bool reverse = false;
    bool paused = false;
    bool cancelled = false;
};

std::list<Tween> tweens;
bool updatingTweens = false;

void release_tween(lua_State* L, Tween& tween) {
    if (tween.targetRef != LUA_NOREF)
        luaL_unref(L, LUA_REGISTRYINDEX, tween.targetRef);
    if (tween.easingRef != LUA_NOREF)
        luaL_unref(L, LUA_REGISTRYINDEX, tween.easingRef);
    if (tween.onCompleteRef != LUA_NOREF)
        luaL_unref(L, LUA_REGISTRYINDEX, tween.onCompleteRef);
    tween.targetRef = LUA_NOREF;
    tween.easingRef = LUA_NOREF;
    tween.onCompleteRef = LUA_NOREF;
}

int l_tween(lua_State* L) {
    luaL_argcheck(L, lua_istable(L, 1) || lua_isuserdata(L, 1), 1,
        "tween target must be an object or table");
    luaL_checktype(L, 2, LUA_TTABLE);
    const float duration = static_cast<float>(luaL_checknumber(L, 3));
    luaL_argcheck(L, duration > 0.0f, 3, "tween duration must be greater than zero");
    if (lua_isnoneornil(L, 4)) {
        lua_newtable(L);
    }
    else {
        luaL_checktype(L, 4, LUA_TTABLE);
    }
    const int optionsIndex = lua_absindex(L, 4);

    std::vector<TweenProperty> properties;
    lua_pushnil(L);
    while (lua_next(L, 2) != 0) {
        const char* propertyName = lua_tostring(L, -2);
        if (!propertyName || !lua_isnumber(L, -1)) {
            return luaL_error(L, "tween properties must be named numeric values");
        }
        lua_getfield(L, 1, propertyName);
        if (!lua_isnumber(L, -1)) {
            return luaL_error(L, "tween target property '%s' must be numeric", propertyName);
        }
        properties.push_back({ propertyName,
                              static_cast<float>(lua_tonumber(L, -1)),
                              static_cast<float>(lua_tonumber(L, -2)) });
        lua_pop(L, 2);
    }
    luaL_argcheck(L, !properties.empty(), 2, "tween requires at least one property");
    std::sort(properties.begin(), properties.end(), [](const auto& left, const auto& right) { return left.name < right.name; });

    Tween tween;
    tween.properties = std::move(properties);
    tween.duration = duration;
    lua_getfield(L, optionsIndex, "loop");
    tween.loop = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    lua_getfield(L, optionsIndex, "yoyo");
    tween.yoyo = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);

    lua_getfield(L, optionsIndex, "easing");
    if (!lua_isnil(L, -1) && !lua_isfunction(L, -1)) {
        return luaL_error(L, "tween easing must be a function");
    }
    if (lua_isfunction(L, -1)) {
        tween.easingRef = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    else {
        lua_pop(L, 1);
    }

    lua_getfield(L, optionsIndex, "onComplete");
    if (!lua_isnil(L, -1) && !lua_isfunction(L, -1)) {
        return luaL_error(L, "tween onComplete must be a function");
    }
    if (lua_isfunction(L, -1)) {
        tween.onCompleteRef = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    else {
        lua_pop(L, 1);
    }

    lua_pushvalue(L, 1);
    tween.targetRef = luaL_ref(L, LUA_REGISTRYINDEX);
    tweens.push_back(std::move(tween));
    lua_pushvalue(L, 1);
    return 1;
}

int l_pause(lua_State* L) {
    luaL_argcheck(L, lua_istable(L, 1) || lua_isuserdata(L, 1), 1,
        "pause target must be an object or table");
    for (Tween& tween : tweens) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, tween.targetRef);
        const bool same = lua_rawequal(L, -1, 1) != 0;
        lua_pop(L, 1);
        if (same)
            tween.paused = true;
    }
    return 0;
}

int l_resume(lua_State* L) {
    luaL_argcheck(L, lua_istable(L, 1) || lua_isuserdata(L, 1), 1,
        "resume target must be an object or table");
    for (Tween& tween : tweens) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, tween.targetRef);
        const bool same = lua_rawequal(L, -1, 1) != 0;
        lua_pop(L, 1);
        if (same)
            tween.paused = false;
    }
    return 0;
}

int l_cancel(lua_State* L) {
    luaL_argcheck(L, lua_istable(L, 1) || lua_isuserdata(L, 1), 1,
        "cancel target must be an object or table");
    animation_cancel_target(L, 1);
    return 0;
}

const luaL_Reg animationFunctions[] = {
    { "tween", l_tween },
    { "pause", l_pause },
    { "resume", l_resume },
    { "cancel", l_cancel },
    { nullptr, nullptr } 
};

float tween_eased_value(lua_State* L, const Tween& tween, float progress) {
    if (tween.easingRef == LUA_NOREF)
        return progress;
    lua_rawgeti(L, LUA_REGISTRYINDEX, tween.easingRef);
    lua_pushnumber(L, progress);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx.animation] easing callback failed: "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 1);
        return progress;
    }
    if (!lua_isnumber(L, -1)) {
        std::cerr << "[onyx.animation] easing callback must return a number\n";
        lua_pop(L, 1);
        return progress;
    }
    const float eased = static_cast<float>(lua_tonumber(L, -1));
    lua_pop(L, 1);
    return eased;
}

void set_tween_properties(lua_State* L, const Tween& tween, float progress) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, tween.targetRef);
    const int targetIndex = lua_gettop(L);
    for (const TweenProperty& property : tween.properties) {
        const float from = tween.reverse ? property.to : property.from;
        const float to = tween.reverse ? property.from : property.to;
        lua_pushnumber(L, from + (to - from) * progress);
        lua_setfield(L, targetIndex, property.name.c_str());
    }
    lua_pop(L, 1);
}

void call_complete(lua_State* L, const Tween& tween) {
    if (tween.onCompleteRef == LUA_NOREF)
        return;
    lua_rawgeti(L, LUA_REGISTRYINDEX, tween.onCompleteRef);
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        const char* error = lua_tostring(L, -1);
        std::cerr << "[onyx.animation] onComplete callback failed: "
            << (error ? error : "unknown Lua error") << "\n";
        lua_pop(L, 1);
    }
}

} // namespace

void register_animation(lua_State* L) {
    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, animationFunctions, 0);
    lua_setfield(L, -2, "animation");
    lua_pop(L, 1);
}

void animation_update(lua_State* L, float deltaTime) {
    const size_t initialTweenCount = tweens.size();
    auto iterator = tweens.begin();
    updatingTweens = true;
    for (size_t processed = 0;
        processed < initialTweenCount && iterator != tweens.end();
        ++processed) {
        auto current = iterator++;
        Tween& tween = *current;
        if (tween.cancelled) {
            release_tween(L, tween);
            tweens.erase(current);
            continue;
        }
        if (tween.paused) {
            continue;
        }

        tween.elapsed += deltaTime;
        const bool completedLeg = tween.elapsed >= tween.duration;
        const float progress = std::clamp(tween.elapsed / tween.duration, 0.0f, 1.0f);
        set_tween_properties(L, tween, tween_eased_value(L, tween, progress));

        if (!completedLeg) {
            continue;
        }

        if (tween.yoyo) {
            if (tween.reverse) {
                call_complete(L, tween);
                if (tween.cancelled) {
                    release_tween(L, tween);
                    tweens.erase(current);
                    continue;
                }
                if (!tween.loop) {
                    release_tween(L, tween);
                    tweens.erase(current);
                    continue;
                }
                tween.reverse = false;
                tween.elapsed = std::fmod(tween.elapsed, tween.duration);
            }
            else {
                tween.reverse = true;
                tween.elapsed = std::fmod(tween.elapsed, tween.duration);
            }
        }
        else {
            call_complete(L, tween);
            if (tween.cancelled) {
                release_tween(L, tween);
                tweens.erase(current);
                continue;
            }
            if (!tween.loop) {
                release_tween(L, tween);
                tweens.erase(current);
                continue;
            }
            tween.elapsed = std::fmod(tween.elapsed, tween.duration);
        }
    }
    updatingTweens = false;
}

void animation_cancel_target(lua_State* L, int targetIndex) {
    targetIndex = lua_absindex(L, targetIndex);
    for (auto iterator = tweens.begin(); iterator != tweens.end();) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, iterator->targetRef);
        const bool same = lua_rawequal(L, -1, targetIndex) != 0;
        lua_pop(L, 1);
        if (!same) {
            ++iterator;
            continue;
        }
        if (updatingTweens) {
            iterator->cancelled = true;
            ++iterator;
        }
        else {
            release_tween(L, *iterator);
            iterator = tweens.erase(iterator);
        }
    }
}

void animation_shutdown(lua_State* L) {
    for (Tween& tween : tweens)
        release_tween(L, tween);
    tweens.clear();
    updatingTweens = false;
}
