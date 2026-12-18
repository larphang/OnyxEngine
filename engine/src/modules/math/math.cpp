#include "math.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <string>

extern "C" {
#include "lua_compat.hpp"
}

namespace {

std::mt19937 randomGenerator(std::random_device{}());

int l_lerp(lua_State* L) {
    const double from = luaL_checknumber(L, 1);
    const double to = luaL_checknumber(L, 2);
    const double amount = luaL_checknumber(L, 3);
    lua_pushnumber(L, from + (to - from) * amount);
    return 1;
}

int l_clamp(lua_State* L) {
    const double value = luaL_checknumber(L, 1);
    const double minimum = luaL_checknumber(L, 2);
    const double maximum = luaL_checknumber(L, 3);
    luaL_argcheck(L, minimum <= maximum, 2, "minimum cannot exceed maximum");
    lua_pushnumber(L, std::clamp(value, minimum, maximum));
    return 1;
}

int l_random(lua_State* L) {
    const int argumentCount = lua_gettop(L);
    double minimum = 0.0;
    double maximum = 1.0;
    if (argumentCount == 1) {
        maximum = luaL_checknumber(L, 1);
        minimum = std::floor(maximum) == maximum ? 1.0 : 0.0;
    }
    else if (argumentCount >= 2) {
        minimum = luaL_checknumber(L, 1);
        maximum = luaL_checknumber(L, 2);
    }
    luaL_argcheck(L, minimum <= maximum, 1, "minimum cannot exceed maximum");
    if (std::floor(minimum) == minimum && std::floor(maximum) == maximum) {
        const auto low = static_cast<lua_Integer>(minimum);
        const auto high = static_cast<lua_Integer>(maximum);
        lua_pushinteger(L, std::uniform_int_distribution<lua_Integer>(low, high)(randomGenerator));
    }
    else {
        lua_pushnumber(L, std::uniform_real_distribution<double>(minimum, maximum)(randomGenerator));
    }
    return 1;
}

int l_linear(lua_State* L) {
    lua_pushnumber(L, luaL_checknumber(L, 1));
    return 1;
}

enum class EasingFamily {
    Quad,
    Cube,
    Quart,
    Quint,
    Sine,
    Expo,
    Circ,
    Elastic,
    Back,
    Bounce
};

enum class EasingMode {
    In,
    Out,
    InOut
};

double ease_bounce_out(double t) {
    constexpr double n = 7.5625;
    constexpr double d = 2.75;
    if (t < 1.0 / d) return n * t * t;
    if (t < 2.0 / d) {
        t -= 1.5 / d;
        return n * t * t + 0.75;
    }
    if (t < 2.5 / d) {
        t -= 2.25 / d;
        return n * t * t + 0.9375;
    }
    t -= 2.625 / d;
    return n * t * t + 0.984375;
}

double ease_value(EasingFamily family, EasingMode mode, double t) {
    if (family == EasingFamily::Bounce) {
        if (mode == EasingMode::Out) return ease_bounce_out(t);
        if (mode == EasingMode::In) return 1.0 - ease_bounce_out(1.0 - t);
        return t < 0.5
            ? (1.0 - ease_bounce_out(1.0 - 2.0 * t)) * 0.5
            : (1.0 + ease_bounce_out(2.0 * t - 1.0)) * 0.5;
    }

    if (family == EasingFamily::Elastic) {
        if (t == 0.0 || t == 1.0) return t;
        if (mode == EasingMode::In) {
            constexpr double period = 2.0 * 3.14159265358979323846 / 3.0;
            return -std::pow(2.0, 10.0 * t - 10.0)
                * std::sin((10.0 * t - 10.75) * period);
        }
        if (mode == EasingMode::Out) {
            constexpr double period = 2.0 * 3.14159265358979323846 / 3.0;
            return std::pow(2.0, -10.0 * t)
                * std::sin((10.0 * t - 0.75) * period) + 1.0;
        }
        constexpr double period = 2.0 * 3.14159265358979323846 / 4.5;
        return t < 0.5
            ? -(std::pow(2.0, 20.0 * t - 10.0)
                * std::sin((20.0 * t - 11.125) * period)) * 0.5
            : std::pow(2.0, -20.0 * t + 10.0)
            * std::sin((20.0 * t - 11.125) * period) * 0.5 + 1.0;
    }

    if (family == EasingFamily::Back) {
        constexpr double c1 = 1.70158;
        constexpr double c3 = c1 + 1.0;
        constexpr double c2 = c1 * 1.525;
        if (mode == EasingMode::In) return c3 * t * t * t - c1 * t * t;
        if (mode == EasingMode::Out) {
            const double shifted = t - 1.0;
            return 1.0 + c3 * shifted * shifted * shifted
                + c1 * shifted * shifted;
        }
        return t < 0.5
            ? (std::pow(2.0 * t, 2.0) * ((c2 + 1.0) * 2.0 * t - c2)) * 0.5
            : (std::pow(2.0 * t - 2.0, 2.0)
                * ((c2 + 1.0) * (2.0 * t - 2.0) + c2) + 2.0) * 0.5;
    }

    if (family == EasingFamily::Sine) {
        if (mode == EasingMode::In) {
            return 1.0 - std::cos((t * 3.14159265358979323846) * 0.5);
        }
        if (mode == EasingMode::Out) {
            return std::sin((t * 3.14159265358979323846) * 0.5);
        }
        return -(std::cos(3.14159265358979323846 * t) - 1.0) * 0.5;
    }

    if (family == EasingFamily::Expo) {
        if (mode == EasingMode::In) return t == 0.0 ? 0.0 : std::pow(2.0, 10.0 * t - 10.0);
        if (mode == EasingMode::Out) {
            return t == 1.0 ? 1.0 : 1.0 - std::pow(2.0, -10.0 * t);
        }
        if (t == 0.0 || t == 1.0) return t;
        return t < 0.5
            ? std::pow(2.0, 20.0 * t - 10.0) * 0.5
            : (2.0 - std::pow(2.0, -20.0 * t + 10.0)) * 0.5;
    }

    if (family == EasingFamily::Circ) {
        if (mode == EasingMode::In) return 1.0 - std::sqrt(1.0 - t * t);
        if (mode == EasingMode::Out) {
            const double shifted = t - 1.0;
            return std::sqrt(1.0 - shifted * shifted);
        }
        return t < 0.5
            ? (1.0 - std::sqrt(1.0 - std::pow(2.0 * t, 2.0))) * 0.5
            : (std::sqrt(1.0 - std::pow(-2.0 * t + 2.0, 2.0)) + 1.0) * 0.5;
    }

    int power = 2;
    switch (family) {
    case EasingFamily::Cube: power = 3; break;
    case EasingFamily::Quart: power = 4; break;
    case EasingFamily::Quint: power = 5; break;
    default: break;
    }
    if (mode == EasingMode::In) return std::pow(t, power);
    if (mode == EasingMode::Out) return 1.0 - std::pow(1.0 - t, power);
    return t < 0.5
        ? std::pow(2.0, power - 1) * std::pow(t, power)
        : 1.0 - std::pow(-2.0 * t + 2.0, power) * 0.5;
}

int l_easing(lua_State* L) {
    const int encoded = static_cast<int>(lua_tointeger(L, lua_upvalueindex(1)));
    const auto family = static_cast<EasingFamily>(encoded / 3);
    const auto mode = static_cast<EasingMode>(encoded % 3);
    const double t = luaL_checknumber(L, 1);
    lua_pushnumber(L, ease_value(family, mode, t));
    return 1;
}

void set_easing_function(lua_State* L, const std::string& name,
    EasingFamily family, EasingMode mode) {
    const int encoded = static_cast<int>(family) * 3 + static_cast<int>(mode);
    lua_pushinteger(L, encoded);
    lua_pushcclosure(L, l_easing, 1);
    lua_setfield(L, -2, name.c_str());
}

void register_easing_functions(lua_State* L) {
    lua_pushcfunction(L, l_linear);
    lua_setfield(L, -2, "linear");
    lua_pushcfunction(L, l_linear);
    lua_setfield(L, -2, "easeLinear");

    const struct {
        const char* name;
        EasingFamily family;
    } families[] = {
        { "quad", EasingFamily::Quad },
        { "cube", EasingFamily::Cube },
        { "quart", EasingFamily::Quart },
        { "quint", EasingFamily::Quint },
        { "sine", EasingFamily::Sine },
        { "expo", EasingFamily::Expo },
        { "circ", EasingFamily::Circ },
        { "elastic", EasingFamily::Elastic },
        { "back", EasingFamily::Back },
        { "bounce", EasingFamily::Bounce }
    };
    const struct {
        const char* name;
        EasingMode mode;
    } modes[] = {
        { "In", EasingMode::In },
        { "Out", EasingMode::Out },
        { "InOut", EasingMode::InOut }
    };

    for (const auto& family : families) {
        for (const auto& mode : modes) {
            const std::string haxeName = std::string(family.name) + mode.name;
            const std::string easeName = "ease" + std::string(mode.name)
                + static_cast<char>(family.name[0] - 'a' + 'A')
                + std::string(family.name + 1);
            set_easing_function(L, haxeName, family.family, mode.mode);
            set_easing_function(L, easeName, family.family, mode.mode);
        }
    }

    set_easing_function(L, "easeIn", EasingFamily::Quad, EasingMode::In);
    set_easing_function(L, "easeOut", EasingFamily::Quad, EasingMode::Out);
    set_easing_function(L, "easeInOut", EasingFamily::Quad, EasingMode::InOut);
}

const luaL_Reg mathFunctions[] = {
    { "lerp", l_lerp },
    { "clamp", l_clamp },
    { "random", l_random },
    { nullptr, nullptr }
};

} // namespace

void register_math(lua_State* L) {
    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, mathFunctions, 0);
    lua_newtable(L);
    register_easing_functions(L);
    lua_setfield(L, -2, "easing");
    lua_setfield(L, -2, "math");
    lua_pop(L, 1);
}
