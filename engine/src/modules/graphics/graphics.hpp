#pragma once

#include <filesystem>
#include <string>

#include <bgfx/bgfx.h>
#include <SDL3/SDL.h>

extern "C" {
#include "lua_compat.hpp"
}

enum class GraphicsScaleMode {
    Stretch,
    Letterbox,
    None,
    Window
};

struct GraphicsConfig {
    std::string title = "Onyx";
    int width = 800;
    int height = 600;
    bool fullscreen = false;
    bool vsync = true;
    int ups = 0;
    GraphicsScaleMode scaleMode = GraphicsScaleMode::Letterbox;
    bool debug = false;
    std::string renderer = "auto";
    std::string identity = "OnyxGame";
};

extern GraphicsConfig gGraphicsConfig;

struct GraphicsColor {
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

bool init_graphics(const GraphicsConfig& config);
void shutdown_graphics();
void graphics_pump_events(lua_State* L);
void graphics_begin_frame();
void graphics_end_frame(lua_State* L, double dps, double ups, int luaMemoryKb);
double graphics_get_refresh_rate();
bool graphics_begin_screen_buffer(bgfx::FrameBufferHandle framebuffer,
    int width, int height, std::string& error);
void graphics_end_screen_buffer();
void graphics_blit_to_readback(bgfx::TextureHandle source,
    bgfx::TextureHandle destination);
bool graphics_is_screen_buffer_active(bgfx::FrameBufferHandle framebuffer);
void graphics_destroy_screen_buffer(bgfx::FrameBufferHandle framebuffer);
void graphics_map_window_to_game(float windowX, float windowY,
    float& gameX, float& gameY);
bool graphics_draw_rectangle(float x, float y, float width, float height,
    const GraphicsColor& color, bool outline);
bool graphics_draw_circle(float x, float y, float radius,
    const GraphicsColor& color, bool outline);
bool graphics_draw_texture(bgfx::TextureHandle texture, float x, float y,
    float width, float height,
    bgfx::ProgramHandle program = BGFX_INVALID_HANDLE,
    float rotation = 0.0f,
    float originX = 0.0f,
    float originY = 0.0f);
void graphics_set_color(const GraphicsColor& color);
void graphics_transform_translate(float x, float y);
void graphics_transform_scale(float x, float y);
void graphics_transform_rotate(float angle);
void graphics_transform_push();
bool graphics_transform_pop();
void graphics_transform_reset();
void graphics_transform_point(float x, float y, float& outputX, float& outputY);
bgfx::ProgramHandle graphics_load_shader_program(const std::string& name,
    std::string& error);
bool graphics_shader_is_initialized();
void graphics_destroy_shader_program(bgfx::ProgramHandle program);
bgfx::TextureHandle graphics_create_texture(SDL_Surface* surface, std::string& error);
bool graphics_draw_debug_text(const std::string& text, float x, float y);
std::string graphics_asset_path(const std::string& path);
int graphics_screen_width();
int graphics_screen_height();
float graphics_global_padding();
void graphics_set_global_padding(float padding);
void graphics_set_asset_root(const std::filesystem::path& root);

void register_graphics(lua_State* L);
