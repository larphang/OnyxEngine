#include "graphics_shader.hpp"

#include <new>
#include <string>
#include <unordered_map>

extern "C" {
#include "lua_compat.hpp"
}

#include "graphics.hpp"

namespace {

constexpr const char* shaderMetatable = "Onyx.Shader";

struct ShaderObject {
    bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
    std::unordered_map<std::string, bgfx::UniformHandle> uniforms;
    bool alive = true;
};

ShaderObject** check_shader_userdata(lua_State* L, int index) {
    return static_cast<ShaderObject**>(luaL_checkudata(L, index, shaderMetatable));
}

ShaderObject* check_shader(lua_State* L, int index) {
    ShaderObject** userdata = check_shader_userdata(L, index);
    luaL_argcheck(L, *userdata != nullptr, index, "shader has been destroyed");
    return *userdata;
}

void destroy_shader(ShaderObject* shader) {
    if (!shader->alive) return;
    if (graphics_shader_is_initialized()) {
        for (const auto& uniform : shader->uniforms) {
            if (bgfx::isValid(uniform.second)) bgfx::destroy(uniform.second);
        }
        graphics_destroy_shader_program(shader->program);
    }
    shader->uniforms.clear();
    shader->program = BGFX_INVALID_HANDLE;
    shader->alive = false;
}

void push_method(lua_State* L, const char* key) {
    luaL_getmetatable(L, shaderMetatable);
    lua_getfield(L, -1, "__methods");
    lua_getfield(L, -1, key);
    lua_remove(L, -2);
    lua_remove(L, -2);
}

int shader_index(lua_State* L) {
    const char* key = luaL_checkstring(L, 2);
    push_method(L, key);
    return 1;
}

int shader_newindex(lua_State* L) {
    return luaL_error(L, "shader properties are read-only");
}

int shader_send(lua_State* L) {
    ShaderObject* shader = check_shader(L, 1);
    luaL_argcheck(L, shader->alive, 1, "object has been destroyed");
    const char* name = luaL_checkstring(L, 2);
    luaL_argcheck(L, name[0] != '\0', 2, "uniform name cannot be empty");
    const float value[] = {
        static_cast<float>(luaL_checknumber(L, 3)),
        static_cast<float>(luaL_checknumber(L, 4)),
        static_cast<float>(luaL_checknumber(L, 5)),
        static_cast<float>(luaL_checknumber(L, 6))
    };
    auto uniform = shader->uniforms.find(name);
    if (uniform == shader->uniforms.end()) {
        const bgfx::UniformHandle handle =
            bgfx::createUniform(name, bgfx::UniformType::Vec4);
        if (!bgfx::isValid(handle)) {
            return luaL_error(L, "could not create vec4 shader uniform '%s'", name);
        }
        uniform = shader->uniforms.emplace(name, handle).first;
    }
    bgfx::setUniform(uniform->second, value);
    return 0;
}

int shader_destroy(lua_State* L) {
    destroy_shader(check_shader(L, 1));
    return 0;
}

int shader_gc(lua_State* L) {
    ShaderObject** userdata = check_shader_userdata(L, 1);
    if (*userdata) {
        destroy_shader(*userdata);
        delete* userdata;
        *userdata = nullptr;
    }
    return 0;
}

int load_shader(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    std::string error;
    const bgfx::ProgramHandle program = graphics_load_shader_program(name, error);
    if (!bgfx::isValid(program)) {
        return luaL_error(L, "could not load shader '%s': %s", name, error.c_str());
    }

    auto** userdata = static_cast<ShaderObject**>(
        lua_newuserdata(L, sizeof(ShaderObject*)));
    *userdata = nullptr;
    ShaderObject* shader = new (std::nothrow) ShaderObject();
    if (!shader) {
        graphics_destroy_shader_program(program);
        return luaL_error(L, "could not allocate shader object");
    }
    shader->program = program;
    *userdata = shader;
    luaL_getmetatable(L, shaderMetatable);
    lua_setmetatable(L, -2);
    return 1;
}

void register_shader_metatable(lua_State* L) {
    luaL_newmetatable(L, shaderMetatable);
    lua_pushcfunction(L, shader_index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, shader_newindex);
    lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, shader_gc);
    lua_setfield(L, -2, "__gc");
    lua_newtable(L);
    const luaL_Reg methods[] = {
        { "send", shader_send },
        { "destroy", shader_destroy },
        { nullptr, nullptr }
    };
    luaL_setfuncs(L, methods, 0);
    lua_setfield(L, -2, "__methods");
    lua_pop(L, 1);
}

} // namespace

void register_graphics_shaders(lua_State* L) {
    register_shader_metatable(L);
    lua_getglobal(L, "onyx");
    lua_pushcfunction(L, load_shader);
    lua_setfield(L, -2, "loadShader");
    lua_pop(L, 1);
}

bgfx::ProgramHandle graphics_shader_program(lua_State* L, int index) {
    ShaderObject* shader = check_shader(L, index);
    luaL_argcheck(L, shader->alive, index, "object has been destroyed");
    return shader->program;
}
