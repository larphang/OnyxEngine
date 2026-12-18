#include "graphics_objects.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>
extern "C" {
#include "lua_compat.hpp"
}

#include "graphics.hpp"
#include "graphics_shader.hpp"
#include "modules/animation/animation.hpp"

namespace {

constexpr const char* imageMetatable = "Onyx.Image";
constexpr const char* textMetatable = "Onyx.Text";
constexpr const char* fontMetatable = "Onyx.Font";
constexpr const char* screenBufferMetatable = "Onyx.ScreenBuffer";
constexpr const char* imageDataMetatable = "Onyx.ImageData";
int nextObjectId = 1;
constexpr size_t textCacheLimit = 384;

struct FontObject {
    std::string path;
    float size = 16.0f;
};

std::string selectedFontPath = "Arial";
float selectedFontSize = 16.0f;
std::unordered_map<std::string, int> textCache;
std::vector<std::string> textCacheOrder;

struct ImageObject {
    bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    int id = 0;
    bool alive = true;
};

struct TextObject {
    bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
    TTF_Font* font = nullptr;
    std::string value;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    int id = 0;
    bool alive = true;
};

struct ScreenBufferObject {
    bgfx::FrameBufferHandle framebuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
    int width = 0;
    int height = 0;
    int id = 0;
    bool alive = true;
    bool rendered = false;
};

struct ImageDataStorage {
    std::vector<uint8_t> pixels;
    bgfx::TextureHandle readbackTexture = BGFX_INVALID_HANDLE;
    uint32_t readyFrame = 0;
    bool ready = false;
};

struct ImageDataObject {
    std::shared_ptr<ImageDataStorage> storage;
    int width = 0;
    int height = 0;
};

std::vector<std::shared_ptr<ImageDataStorage>> pendingImageData;

ImageObject* check_image(lua_State* L, int index) {
    return static_cast<ImageObject*>(luaL_checkudata(L, index, imageMetatable));
}

TextObject* check_text(lua_State* L, int index) {
    return static_cast<TextObject*>(luaL_checkudata(L, index, textMetatable));
}

FontObject* check_font(lua_State* L, int index) {
    return static_cast<FontObject*>(luaL_checkudata(L, index, fontMetatable));
}

ScreenBufferObject* check_screen_buffer(lua_State* L, int index) {
    return static_cast<ScreenBufferObject*>(
        luaL_checkudata(L, index, screenBufferMetatable));
}

ImageDataObject* check_image_data(lua_State* L, int index) {
    return static_cast<ImageDataObject*>(luaL_checkudata(L, index, imageDataMetatable));
}

void require_alive(lua_State* L, bool alive) {
    luaL_argcheck(L, alive, 1, "object has been destroyed");
}

void destroy_image(ImageObject* image) {
    if (!image->alive) return;
    if (bgfx::isValid(image->texture)) bgfx::destroy(image->texture);
    image->texture = BGFX_INVALID_HANDLE;
    image->alive = false;
}

void destroy_text(TextObject* text) {
    if (text->alive) {
        if (bgfx::isValid(text->texture)) bgfx::destroy(text->texture);
        text->texture = BGFX_INVALID_HANDLE;
        if (text->font) {
            TTF_CloseFont(text->font);
            text->font = nullptr;
        }
        text->alive = false;
    }
}

void destroy_screen_buffer(ScreenBufferObject* buffer) {
    if (!buffer->alive) return;
    graphics_destroy_screen_buffer(buffer->framebuffer);
    buffer->framebuffer = BGFX_INVALID_HANDLE;
    buffer->texture = BGFX_INVALID_HANDLE;
    buffer->alive = false;
}

template<typename Object>
void set_position(lua_State* L, Object* object) {
    if (lua_type(L, 2) == LUA_TNUMBER) {
        object->x = static_cast<float>(luaL_checknumber(L, 2));
        object->y = static_cast<float>(luaL_checknumber(L, 3));
        return;
    }

    const char* preset = luaL_checkstring(L, 2);
    const float width = static_cast<float>(graphics_screen_width());
    const float height = static_cast<float>(graphics_screen_height());
    const float padding = graphics_global_padding();
    const std::string name(preset);

    if (name == "center") {
        object->x = (width - object->width) * 0.5f;
        object->y = (height - object->height) * 0.5f;
    }
    else if (name == "top-left") {
        object->x = padding;
        object->y = padding;
    }
    else if (name == "top-right") {
        object->x = width - object->width - padding;
        object->y = padding;
    }
    else if (name == "bottom-left") {
        object->x = padding;
        object->y = height - object->height - padding;
    }
    else if (name == "bottom-right") {
        object->x = width - object->width - padding;
        object->y = height - object->height - padding;
    }
    else if (name == "top") {
        object->x = (width - object->width) * 0.5f;
        object->y = padding;
    }
    else if (name == "bottom") {
        object->x = (width - object->width) * 0.5f;
        object->y = height - object->height - padding;
    }
    else if (name == "left") {
        object->x = padding;
        object->y = (height - object->height) * 0.5f;
    }
    else if (name == "right") {
        object->x = width - object->width - padding;
        object->y = (height - object->height) * 0.5f;
    }
    else {
        luaL_argerror(L, 2, "unknown position preset");
    }
}

template<typename Object>
int get_position(lua_State* L, Object* object) {
    lua_pushnumber(L, object->x);
    lua_pushnumber(L, object->y);
    return 2;
}

void push_method(lua_State* L, const char* metatable, const char* key) {
    luaL_getmetatable(L, metatable);
    lua_getfield(L, -1, "__methods");
    lua_getfield(L, -1, key);
    lua_remove(L, -2);
    lua_remove(L, -2);
}

int image_index(lua_State* L) {
    ImageObject* image = check_image(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (std::string(key) == "x") {
        lua_pushnumber(L, image->x);
        return 1;
    }
    if (std::string(key) == "y") {
        lua_pushnumber(L, image->y);
        return 1;
    }
    push_method(L, imageMetatable, key);
    return 1;
}

int image_newindex(lua_State* L) {
    ImageObject* image = check_image(L, 1);
    require_alive(L, image->alive);
    const char* key = luaL_checkstring(L, 2);
    if (std::string(key) == "x") {
        image->x = static_cast<float>(luaL_checknumber(L, 3));
        return 0;
    }
    if (std::string(key) == "y") {
        image->y = static_cast<float>(luaL_checknumber(L, 3));
        return 0;
    }
    return luaL_error(L, "image property '%s' is read-only or unknown", key);
}

int text_index(lua_State* L) {
    TextObject* text = check_text(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (std::string(key) == "x") {
        lua_pushnumber(L, text->x);
        return 1;
    }
    if (std::string(key) == "y") {
        lua_pushnumber(L, text->y);
        return 1;
    }
    push_method(L, textMetatable, key);
    return 1;
}

int text_newindex(lua_State* L) {
    TextObject* text = check_text(L, 1);
    require_alive(L, text->alive);
    const char* key = luaL_checkstring(L, 2);
    if (std::string(key) == "x") {
        text->x = static_cast<float>(luaL_checknumber(L, 3));
        return 0;
    }
    if (std::string(key) == "y") {
        text->y = static_cast<float>(luaL_checknumber(L, 3));
        return 0;
    }
    return luaL_error(L, "text property '%s' is read-only or unknown", key);
}

int screen_buffer_index(lua_State* L) {
    check_screen_buffer(L, 1);
    const char* key = luaL_checkstring(L, 2);
    push_method(L, screenBufferMetatable, key);
    return 1;
}

int screen_buffer_newindex(lua_State* L) {
    check_screen_buffer(L, 1);
    return luaL_error(L, "screen buffer properties are read-only");
}

int image_data_index(lua_State* L) {
    check_image_data(L, 1);
    const char* key = luaL_checkstring(L, 2);
    push_method(L, imageDataMetatable, key);
    return 1;
}

int image_data_newindex(lua_State* L) {
    check_image_data(L, 1);
    return luaL_error(L, "image data properties are read-only");
}

int image_destroy(lua_State* L) {
    animation_cancel_target(L, 1);
    destroy_image(check_image(L, 1));
    return 0;
}

int image_gc(lua_State* L) {
    ImageObject* image = check_image(L, 1);
    destroy_image(image);
    image->~ImageObject();
    return 0;
}

int text_destroy(lua_State* L) {
    animation_cancel_target(L, 1);
    destroy_text(check_text(L, 1));
    return 0;
}

int text_gc(lua_State* L) {
    TextObject* text = check_text(L, 1);
    destroy_text(text);
    text->~TextObject();
    return 0;
}

int screen_buffer_destroy(lua_State* L) {
    ScreenBufferObject* buffer = check_screen_buffer(L, 1);
    require_alive(L, buffer->alive);
    luaL_argcheck(L, !graphics_is_screen_buffer_active(buffer->framebuffer), 1,
        "cannot destroy a screen buffer while rendering to it");
    destroy_screen_buffer(buffer);
    return 0;
}

int screen_buffer_gc(lua_State* L) {
    ScreenBufferObject* buffer = check_screen_buffer(L, 1);
    destroy_screen_buffer(buffer);
    buffer->~ScreenBufferObject();
    return 0;
}

int image_data_gc(lua_State* L) {
    ImageDataObject* imageData = check_image_data(L, 1);
    imageData->~ImageDataObject();
    return 0;
}

int image_draw(lua_State* L) {
    ImageObject* image = check_image(L, 1);
    require_alive(L, image->alive);
    bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
    float x = image->x;
    float y = image->y;
    float width = image->width;
    float height = image->height;
    float rotation = 0.0f;
    float originX = 0.0f;
    float originY = 0.0f;
    if (lua_isuserdata(L, 2)) {
        program = graphics_shader_program(L, 2);
    }
    else {
        x = static_cast<float>(luaL_optnumber(L, 2, x));
        y = static_cast<float>(luaL_optnumber(L, 3, y));
        rotation = static_cast<float>(luaL_optnumber(L, 4, 0.0));
        const float scaleX = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        const float scaleY = static_cast<float>(luaL_optnumber(L, 6, scaleX));
        originX = static_cast<float>(luaL_optnumber(L, 7, 0.0)) * scaleX;
        originY = static_cast<float>(luaL_optnumber(L, 8, 0.0)) * scaleY;
        width *= scaleX;
        height *= scaleY;
    }
    if (!graphics_draw_texture(image->texture, x, y, width, height, program,
        rotation, originX, originY)) {
        return luaL_error(L, "could not draw image: bgfx graphics frame is not active");
    }
    return 0;
}

int text_draw(lua_State* L) {
    TextObject* text = check_text(L, 1);
    require_alive(L, text->alive);
    if (!bgfx::isValid(text->texture)) return 0;
    bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
    float x = text->x;
    float y = text->y;
    float width = text->width;
    float height = text->height;
    float rotation = 0.0f;
    float originX = 0.0f;
    float originY = 0.0f;
    if (lua_isuserdata(L, 2)) {
        program = graphics_shader_program(L, 2);
    }
    else {
        x = static_cast<float>(luaL_optnumber(L, 2, x));
        y = static_cast<float>(luaL_optnumber(L, 3, y));
        rotation = static_cast<float>(luaL_optnumber(L, 4, 0.0));
        const float scaleX = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        const float scaleY = static_cast<float>(luaL_optnumber(L, 6, scaleX));
        originX = static_cast<float>(luaL_optnumber(L, 7, 0.0)) * scaleX;
        originY = static_cast<float>(luaL_optnumber(L, 8, 0.0)) * scaleY;
        width *= scaleX;
        height *= scaleY;
    }
    if (!graphics_draw_texture(text->texture, x, y, width, height, program,
        rotation, originX, originY)) {
        return luaL_error(L, "could not draw text: bgfx graphics frame is not active");
    }
    return 0;
}

int screen_buffer_draw(lua_State* L) {
    ScreenBufferObject* buffer = check_screen_buffer(L, 1);
    require_alive(L, buffer->alive);
    luaL_argcheck(L, !graphics_is_screen_buffer_active(buffer->framebuffer), 1,
        "cannot draw a screen buffer while rendering to it");

    bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
    float x = 0.0f;
    float y = 0.0f;
    float width = static_cast<float>(buffer->width);
    float height = static_cast<float>(buffer->height);
    float rotation = 0.0f;
    float originX = 0.0f;
    float originY = 0.0f;
    if (lua_isuserdata(L, 2)) {
        program = graphics_shader_program(L, 2);
    }
    else {
        x = static_cast<float>(luaL_optnumber(L, 2, x));
        y = static_cast<float>(luaL_optnumber(L, 3, y));
        rotation = static_cast<float>(luaL_optnumber(L, 4, 0.0));
        const float scaleX = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        const float scaleY = static_cast<float>(luaL_optnumber(L, 6, scaleX));
        originX = static_cast<float>(luaL_optnumber(L, 7, 0.0)) * scaleX;
        originY = static_cast<float>(luaL_optnumber(L, 8, 0.0)) * scaleY;
        width *= scaleX;
        height *= scaleY;
    }

    if (!graphics_draw_texture(buffer->texture, x, y, width, height,
        program, rotation, originX, originY)) {
        return luaL_error(L, "could not draw screen buffer: graphics frame is not active");
    }
    return 0;
}

int screen_buffer_render_to(lua_State* L) {
    ScreenBufferObject* buffer = check_screen_buffer(L, 1);
    require_alive(L, buffer->alive);
    luaL_checktype(L, 2, LUA_TFUNCTION);

    std::string error;
    if (!graphics_begin_screen_buffer(buffer->framebuffer, buffer->width,
        buffer->height, error)) {
        return luaL_error(L, "could not render to screen buffer: %s", error.c_str());
    }
    buffer->rendered = true;
    lua_pushvalue(L, 2);
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        graphics_end_screen_buffer();
        return lua_error(L);
    }
    graphics_end_screen_buffer();
    return 0;
}

int screen_buffer_get_image_data(lua_State* L) {
    ScreenBufferObject* buffer = check_screen_buffer(L, 1);
    require_alive(L, buffer->alive);
    if (!buffer->rendered) {
        return luaL_error(L, "screen buffer has not been rendered yet");
    }
    const bgfx::Caps* caps = bgfx::getCaps();
    if (!caps || !(caps->supported & BGFX_CAPS_TEXTURE_READ_BACK)
        || !(caps->supported & BGFX_CAPS_TEXTURE_BLIT)) {
        return luaL_error(L, "GPU texture readback is not supported by this renderer");
    }

    const uint64_t byteCount = static_cast<uint64_t>(buffer->width)
        * static_cast<uint64_t>(buffer->height) * 4;
    if (byteCount > std::numeric_limits<size_t>::max()) {
        return luaL_error(L, "screen buffer is too large to read back");
    }

    std::shared_ptr<ImageDataStorage> storage;
    try {
        storage = std::make_shared<ImageDataStorage>();
        storage->pixels.resize(static_cast<size_t>(byteCount));
    }
    catch (const std::bad_alloc&) {
        storage.reset();
        return luaL_error(L, "not enough memory to read back screen buffer");
    }

    storage->readbackTexture = bgfx::createTexture2D(
        static_cast<uint16_t>(buffer->width),
        static_cast<uint16_t>(buffer->height),
        false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK
        | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
    if (!bgfx::isValid(storage->readbackTexture)) {
        return luaL_error(L, "could not create screen buffer readback texture");
    }

    try {
        pendingImageData.push_back(storage);
    }
    catch (const std::bad_alloc&) {
        bgfx::destroy(storage->readbackTexture);
        storage->readbackTexture = BGFX_INVALID_HANDLE;
        storage.reset();
        return luaL_error(L, "not enough memory to queue screen buffer readback");
    }

    graphics_blit_to_readback(buffer->texture, storage->readbackTexture);
    storage->readyFrame = bgfx::readTexture(
        storage->readbackTexture, storage->pixels.data());
    auto* imageData = new (lua_newuserdata(L, sizeof(ImageDataObject))) ImageDataObject{
        storage, buffer->width, buffer->height
    };
    luaL_getmetatable(L, imageDataMetatable);
    lua_setmetatable(L, -2);
    return 1;
}

int screen_buffer_get_width(lua_State* L) {
    lua_pushinteger(L, check_screen_buffer(L, 1)->width);
    return 1;
}

int screen_buffer_get_height(lua_State* L) {
    lua_pushinteger(L, check_screen_buffer(L, 1)->height);
    return 1;
}

int screen_buffer_get_id(lua_State* L) {
    lua_pushinteger(L, check_screen_buffer(L, 1)->id);
    return 1;
}

int image_data_is_ready(lua_State* L) {
    const ImageDataObject* imageData = check_image_data(L, 1);
    lua_pushboolean(L, imageData->storage && imageData->storage->ready);
    return 1;
}

void require_image_data_ready(lua_State* L, const ImageDataObject* imageData) {
    luaL_argcheck(L, imageData->storage && imageData->storage->ready, 1,
        "image data readback is not ready yet");
}

int image_data_get_width(lua_State* L) {
    lua_pushinteger(L, check_image_data(L, 1)->width);
    return 1;
}

int image_data_get_height(lua_State* L) {
    lua_pushinteger(L, check_image_data(L, 1)->height);
    return 1;
}

int image_data_get_pixel(lua_State* L) {
    const ImageDataObject* imageData = check_image_data(L, 1);
    require_image_data_ready(L, imageData);
    const lua_Integer x = luaL_checkinteger(L, 2);
    const lua_Integer y = luaL_checkinteger(L, 3);
    luaL_argcheck(L, x >= 0 && x < imageData->width, 2,
        "pixel x coordinate is outside the image data");
    luaL_argcheck(L, y >= 0 && y < imageData->height, 3,
        "pixel y coordinate is outside the image data");

    const size_t offset = (static_cast<size_t>(y) * imageData->width
        + static_cast<size_t>(x)) * 4;
    const auto& pixels = imageData->storage->pixels;
    for (size_t channel = 0; channel < 4; ++channel) {
        lua_pushnumber(L, pixels[offset + channel] / 255.0);
    }
    return 4;
}

int image_data_set_pixel(lua_State* L) {
    ImageDataObject* imageData = check_image_data(L, 1);
    require_image_data_ready(L, imageData);
    const lua_Integer x = luaL_checkinteger(L, 2);
    const lua_Integer y = luaL_checkinteger(L, 3);
    luaL_argcheck(L, x >= 0 && x < imageData->width, 2,
        "pixel x coordinate is outside the image data");
    luaL_argcheck(L, y >= 0 && y < imageData->height, 3,
        "pixel y coordinate is outside the image data");

    const size_t offset = (static_cast<size_t>(y) * imageData->width
        + static_cast<size_t>(x)) * 4;
    for (int channel = 0; channel < 3; ++channel) {
        const double value = luaL_checknumber(L, 4 + channel);
        luaL_argcheck(L, value >= 0.0 && value <= 1.0, 4 + channel,
            "color channels must be between zero and one");
        imageData->storage->pixels[offset + channel] =
            static_cast<uint8_t>(value * 255.0);
    }
    const double alpha = luaL_optnumber(L, 7, 1.0);
    luaL_argcheck(L, alpha >= 0.0 && alpha <= 1.0, 7,
        "color channels must be between zero and one");
    imageData->storage->pixels[offset + 3] = static_cast<uint8_t>(alpha * 255.0);
    return 0;
}

int l_graphics_draw(lua_State* L) {
    if (luaL_testudata(L, 1, screenBufferMetatable)) {
        return screen_buffer_draw(L);
    }
    if (luaL_testudata(L, 1, textMetatable)) {
        return text_draw(L);
    }
    return image_draw(L);
}

int image_set_position(lua_State* L) {
    ImageObject* image = check_image(L, 1);
    require_alive(L, image->alive);
    set_position(L, image);
    return 0;
}

int text_set_position(lua_State* L) {
    TextObject* text = check_text(L, 1);
    require_alive(L, text->alive);
    set_position(L, text);
    return 0;
}

int image_get_position(lua_State* L) {
    return get_position(L, check_image(L, 1));
}

int text_get_position(lua_State* L) {
    return get_position(L, check_text(L, 1));
}

int image_get_width(lua_State* L) {
    lua_pushnumber(L, check_image(L, 1)->width);
    return 1;
}

int image_get_height(lua_State* L) {
    lua_pushnumber(L, check_image(L, 1)->height);
    return 1;
}

int text_get_width(lua_State* L) {
    lua_pushnumber(L, check_text(L, 1)->width);
    return 1;
}

int text_get_height(lua_State* L) {
    lua_pushnumber(L, check_text(L, 1)->height);
    return 1;
}

int image_get_id(lua_State* L) {
    lua_pushinteger(L, check_image(L, 1)->id);
    return 1;
}

int text_get_id(lua_State* L) {
    lua_pushinteger(L, check_text(L, 1)->id);
    return 1;
}

std::vector<std::string> layout_text_lines(const std::string& value) {
    constexpr size_t tabWidth = 4;
    std::vector<std::string> lines(1);
    size_t column = 0;

    for (size_t index = 0; index < value.size(); ++index) {
        const unsigned char character = static_cast<unsigned char>(value[index]);
        if (character == '\r' || character == '\n'
            || character == '\v' || character == '\f') {
            if (character == '\r' && index + 1 < value.size()
                && value[index + 1] == '\n') {
                ++index;
            }
            lines.emplace_back();
            column = 0;
        }
        else if (character == '\t') {
            const size_t spaces = tabWidth - column % tabWidth;
            lines.back().append(spaces, ' ');
            column += spaces;
        }
        else if (character == '\b') {
            std::string& line = lines.back();
            if (!line.empty()) {
                size_t start = line.size() - 1;
                while (start > 0
                    && (static_cast<unsigned char>(line[start]) & 0xC0) == 0x80) {
                    --start;
                }
                line.resize(start);
                if (column > 0) --column;
            }
        }
        else if (character >= 0x20) {
            lines.back().push_back(static_cast<char>(character));
            if ((character & 0xC0) != 0x80) ++column;
        }
    }

    return lines;
}

bool measure_text_width(TTF_Font* font, const std::string& value, int& width) {
    width = 0;
    for (const std::string& line : layout_text_lines(value)) {
        if (line.empty()) continue;
        int lineWidth = 0;
        int lineHeight = 0;
        if (!TTF_GetStringSize(font, line.c_str(), line.size(),
            &lineWidth, &lineHeight)) {
            return false;
        }
        width = std::max(width, lineWidth);
    }
    return true;
}

SDL_Surface* render_text_surface(TTF_Font* font, const std::string& value,
    SDL_Color color) {
    const std::vector<std::string> lines = layout_text_lines(value);
    std::vector<SDL_Surface*> renderedLines;
    renderedLines.reserve(lines.size());

    int width = 0;
    int lineHeight = TTF_GetFontHeight(font);
    for (const std::string& line : lines) {
        if (line.empty()) {
            renderedLines.push_back(nullptr);
            continue;
        }

        SDL_Surface* rendered = TTF_RenderText_Blended(
            font, line.c_str(), line.size(), color);
        if (!rendered) {
            for (SDL_Surface* surface : renderedLines) {
                if (surface) SDL_DestroySurface(surface);
            }
            return nullptr;
        }
        if (!SDL_SetSurfaceBlendMode(rendered, SDL_BLENDMODE_BLEND)) {
            SDL_DestroySurface(rendered);
            for (SDL_Surface* surface : renderedLines) {
                if (surface) SDL_DestroySurface(surface);
            }
            return nullptr;
        }

        width = std::max(width, rendered->w);
        lineHeight = std::max(lineHeight, rendered->h);
        renderedLines.push_back(rendered);
    }

    const int lineSkip = std::max(TTF_GetFontLineSkip(font), lineHeight);
    const int surfaceHeight = lineHeight
        + static_cast<int>(lines.size() - 1) * lineSkip;
    SDL_Surface* surface = SDL_CreateSurface(
        std::max(width, 1), std::max(surfaceHeight, 1), SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        for (SDL_Surface* rendered : renderedLines) {
            if (rendered) SDL_DestroySurface(rendered);
        }
        return nullptr;
    }
    if (!SDL_FillSurfaceRect(surface, nullptr, 0)) {
        SDL_DestroySurface(surface);
        for (SDL_Surface* rendered : renderedLines) {
            if (rendered) SDL_DestroySurface(rendered);
        }
        return nullptr;
    }

    bool success = true;
    for (size_t index = 0; index < renderedLines.size(); ++index) {
        SDL_Surface* rendered = renderedLines[index];
        if (rendered) {
            SDL_Rect destination{ 0, static_cast<int>(index) * lineSkip,
                                  rendered->w, rendered->h };
            if (!SDL_BlitSurface(rendered, nullptr, surface, &destination)) {
                success = false;
            }
            SDL_DestroySurface(rendered);
        }
    }
    if (!success) {
        SDL_DestroySurface(surface);
        return nullptr;
    }
    return surface;
}

int text_set_text(lua_State* L) {
    TextObject* text = check_text(L, 1);
    require_alive(L, text->alive);
    const char* value = luaL_checkstring(L, 2);
    if (text->value == value) return 0;

    SDL_Surface* surface = render_text_surface(
        text->font, value, SDL_Color{ 255, 255, 255, 255 });
    if (!surface) {
        return luaL_error(L, "could not render text: %s", SDL_GetError());
    }

    std::string error;
    bgfx::TextureHandle texture = graphics_create_texture(surface, error);
    const float width = static_cast<float>(surface->w);
    const float height = static_cast<float>(surface->h);
    SDL_DestroySurface(surface);
    if (!bgfx::isValid(texture)) {
        return luaL_error(L, "could not create text texture: %s", error.c_str());
    }
    if (bgfx::isValid(text->texture)) bgfx::destroy(text->texture);
    text->texture = texture;
    text->value = value;
    text->width = width;
    text->height = height;
    return 0;
}

std::string find_font_path(const std::string& font) {
    const std::string requested = graphics_asset_path(font);
    if (std::filesystem::exists(requested)) {
        return requested;
    }

    std::string normalized;
    for (unsigned char ch : font) {
        if (std::isalnum(ch)) {
            normalized.push_back(static_cast<char>(std::tolower(ch)));
        }
    }

    std::vector<std::string> candidates;
    if (normalized == "comicsansms" || normalized == "comic") {
        candidates.push_back("comic.ttf");
    }
    else if (normalized == "arial") {
        candidates.push_back("arial.ttf");
    }
    else if (normalized == "consolas") {
        candidates.push_back("consola.ttf");
    }
    else if (normalized == "segoeui") {
        candidates.push_back("segoeui.ttf");
    }
    else {
        candidates.push_back(font + ".ttf");
        candidates.push_back(font);
    }

    for (const std::string& candidate : candidates) {
        for (const std::filesystem::path& directory : {
                 std::filesystem::path("C:/Windows/Fonts"),
                 std::filesystem::path("/usr/share/fonts/truetype/dejavu"),
                 std::filesystem::path("/usr/share/fonts/truetype/liberation") }) {
            const auto path = directory / candidate;
            if (std::filesystem::exists(path)) return path.string();
        }
    }
    return requested;
}

int l_load_image(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const std::string resolved = graphics_asset_path(path);
    SDL_Surface* surface = IMG_Load(resolved.c_str());
    if (!surface) {
        return luaL_error(L, "could not load image '%s': %s", resolved.c_str(), SDL_GetError());
    }

    const float width = static_cast<float>(surface->w);
    const float height = static_cast<float>(surface->h);
    std::string error;
    bgfx::TextureHandle texture = graphics_create_texture(surface, error);
    SDL_DestroySurface(surface);
    if (!bgfx::isValid(texture)) {
        return luaL_error(L, "could not create image texture for '%s': %s",
            resolved.c_str(), error.c_str());
    }

    auto* image = new (lua_newuserdata(L, sizeof(ImageObject))) ImageObject{
        texture, 0.0f, 0.0f, width, height, nextObjectId++, true
    };
    luaL_getmetatable(L, imageMetatable);
    lua_setmetatable(L, -2);
    return 1;
}

int l_new_screen_buffer(lua_State* L) {
    const lua_Integer requestedWidth = luaL_checkinteger(L, 1);
    const lua_Integer requestedHeight = luaL_checkinteger(L, 2);
    luaL_argcheck(L, requestedWidth > 0
        && requestedWidth <= std::numeric_limits<uint16_t>::max(),
        1, "screen buffer width must be between 1 and 65535");
    luaL_argcheck(L, requestedHeight > 0
        && requestedHeight <= std::numeric_limits<uint16_t>::max(),
        2, "screen buffer height must be between 1 and 65535");

    const bgfx::Caps* caps = bgfx::getCaps();
    if (!caps) {
        return luaL_error(L, "graphics module is not initialized");
    }
    const uint32_t formatFlags =
        caps->formats[static_cast<uint32_t>(bgfx::TextureFormat::RGBA8)];
    if (!(formatFlags & BGFX_CAPS_FORMAT_TEXTURE_2D)
        || !(formatFlags & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER)) {
        return luaL_error(L, "RGBA8 screen buffers are not supported by this renderer");
    }

    const uint64_t textureFlags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
    const uint16_t width = static_cast<uint16_t>(requestedWidth);
    const uint16_t height = static_cast<uint16_t>(requestedHeight);
    bgfx::FrameBufferHandle framebuffer = bgfx::createFrameBuffer(
        width, height, bgfx::TextureFormat::RGBA8, textureFlags);
    if (!bgfx::isValid(framebuffer)) {
        return luaL_error(L, "could not create screen buffer");
    }

    const bgfx::TextureHandle texture = bgfx::getTexture(framebuffer, 0);
    if (!bgfx::isValid(texture)) {
        bgfx::destroy(framebuffer);
        return luaL_error(L, "could not access screen buffer texture");
    }

    auto* buffer = new (lua_newuserdata(L, sizeof(ScreenBufferObject)))
        ScreenBufferObject{
            framebuffer, texture, width, height, nextObjectId++, true, false
    };
    luaL_getmetatable(L, screenBufferMetatable);
    lua_setmetatable(L, -2);
    return 1;
}

int push_text(lua_State* L, const char* value, const std::string& fontName,
    float pointSize) {
    const std::string fontPath = find_font_path(fontName);
    TTF_Font* font = TTF_OpenFont(fontPath.c_str(), pointSize);
    if (!font) {
        return luaL_error(L, "could not open font '%s' (resolved to '%s'): %s",
            fontName, fontPath.c_str(), SDL_GetError());
    }

    SDL_Surface* surface = render_text_surface(
        font, value, SDL_Color{ 255, 255, 255, 255 });
    if (!surface) {
        TTF_CloseFont(font);
        return luaL_error(L, "could not render text: %s", SDL_GetError());
    }

    std::string error;
    bgfx::TextureHandle texture = graphics_create_texture(surface, error);
    if (!bgfx::isValid(texture)) {
        SDL_DestroySurface(surface);
        TTF_CloseFont(font);
        return luaL_error(L, "could not create text texture: %s", error.c_str());
    }

    auto* text = new (lua_newuserdata(L, sizeof(TextObject))) TextObject();
    text->texture = texture;
    text->font = font;
    text->value = value;
    text->width = static_cast<float>(surface->w);
    text->height = static_cast<float>(surface->h);
    text->id = nextObjectId++;
    SDL_DestroySurface(surface);
    luaL_getmetatable(L, textMetatable);
    lua_setmetatable(L, -2);
    return 1;
}

int l_new_text(lua_State* L) {
    const char* value = luaL_checkstring(L, 1);
    const char* fontName = luaL_optstring(L, 2, "Arial");
    const float pointSize = static_cast<float>(luaL_optnumber(L, 3, 16.0));
    luaL_argcheck(L, pointSize > 0.0f, 3, "font size must be greater than zero");
    return push_text(L, value, fontName, pointSize);
}

int push_cached_text(lua_State* L, const char* value) {
    const std::string key = selectedFontPath + "\n"
        + std::to_string(selectedFontSize) + "\n" + value;
    const auto found = textCache.find(key);
    if (found != textCache.end()) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, found->second);
        return 1;
    }

    push_text(L, value, selectedFontPath, selectedFontSize);
    lua_pushvalue(L, -1);
    textCache[key] = luaL_ref(L, LUA_REGISTRYINDEX);
    textCacheOrder.push_back(key);
    if (textCacheOrder.size() > textCacheLimit) {
        const std::string expiredKey = textCacheOrder.front();
        textCacheOrder.erase(textCacheOrder.begin());
        const auto expired = textCache.find(expiredKey);
        if (expired != textCache.end()) {
            luaL_unref(L, LUA_REGISTRYINDEX, expired->second);
            textCache.erase(expired);
        }
    }
    return 1;
}

int l_create_font(lua_State* L) {
    std::string path = "Arial";
    float size = 16.0f;
    if (lua_type(L, 1) == LUA_TNUMBER) {
        size = static_cast<float>(luaL_checknumber(L, 1));
    }
    else {
        path = luaL_optstring(L, 1, "Arial");
        size = static_cast<float>(luaL_optnumber(L, 2, 16.0));
    }
    luaL_argcheck(L, size > 0.0f, 2, "font size must be greater than zero");
    auto* font = new (lua_newuserdata(L, sizeof(FontObject))) FontObject{
        find_font_path(path), size
    };
    luaL_getmetatable(L, fontMetatable);
    lua_setmetatable(L, -2);
    return 1;
}

int font_gc(lua_State* L) {
    check_font(L, 1)->~FontObject();
    return 0;
}

int l_set_font(lua_State* L) {
    if (lua_isnoneornil(L, 1)) {
        selectedFontPath = "Arial";
        selectedFontSize = 16.0f;
        return 0;
    }
    FontObject* font = check_font(L, 1);
    selectedFontPath = font->path;
    selectedFontSize = font->size;
    return 0;
}

int l_get_font(lua_State* L) {
    auto* font = new (lua_newuserdata(L, sizeof(FontObject))) FontObject{
        selectedFontPath, selectedFontSize
    };
    luaL_getmetatable(L, fontMetatable);
    lua_setmetatable(L, -2);
    return 1;
}

TTF_Font* open_font(lua_State* L, FontObject* font) {
    TTF_Font* handle = TTF_OpenFont(font->path.c_str(), font->size);
    if (!handle) {
        luaL_error(L, "could not open font '%s': %s", font->path.c_str(), SDL_GetError());
    }
    return handle;
}

int l_font_get_width(lua_State* L) {
    FontObject* font = check_font(L, 1);
    const char* value = luaL_checkstring(L, 2);
    TTF_Font* handle = open_font(L, font);
    int width = 0;
    const bool success = measure_text_width(handle, value, width);
    TTF_CloseFont(handle);
    if (!success) return luaL_error(L, "could not measure text: %s", SDL_GetError());
    lua_pushinteger(L, width);
    return 1;
}

int l_font_get_height(lua_State* L) {
    FontObject* font = check_font(L, 1);
    TTF_Font* handle = open_font(L, font);
    const int height = TTF_GetFontHeight(handle);
    TTF_CloseFont(handle);
    lua_pushinteger(L, height);
    return 1;
}

int font_index(lua_State* L) {
    luaL_checkudata(L, 1, fontMetatable);
    const char* key = luaL_checkstring(L, 2);
    luaL_getmetatable(L, fontMetatable);
    lua_getfield(L, -1, "__methods");
    lua_getfield(L, -1, key);
    return 1;
}

int value_to_string(lua_State* L, int index, std::string& value) {
    size_t length = 0;
    const char* text = luaL_tolstring(L, index, &length);
    value.assign(text, length);
    lua_pop(L, 1);
    return 0;
}

int l_print(lua_State* L) {
    std::string value;
    value_to_string(L, 1, value);
    const float x = static_cast<float>(luaL_optnumber(L, 2, 0.0));
    const float y = static_cast<float>(luaL_optnumber(L, 3, 0.0));
    const float rotation = static_cast<float>(luaL_optnumber(L, 4, 0.0));
    const float scaleX = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    const float scaleY = static_cast<float>(luaL_optnumber(L, 6, scaleX));
    const float originX = static_cast<float>(luaL_optnumber(L, 7, 0.0)) * scaleX;
    const float originY = static_cast<float>(luaL_optnumber(L, 8, 0.0)) * scaleY;
    push_cached_text(L, value.c_str());
    TextObject* text = check_text(L, -1);
    if (!graphics_draw_texture(text->texture, x, y,
        text->width * scaleX, text->height * scaleY,
        BGFX_INVALID_HANDLE, rotation, originX, originY)) {
        lua_pop(L, 1);
        return luaL_error(L, "could not print text: graphics frame is not active");
    }
    lua_pop(L, 1);
    return 0;
}

int l_printf(lua_State* L) {
    std::string value;
    value_to_string(L, 1, value);
    float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float limit = static_cast<float>(luaL_checknumber(L, 4));
    const char* alignment = luaL_optstring(L, 5, "left");
    push_cached_text(L, value.c_str());
    TextObject* text = check_text(L, -1);
    if (std::string(alignment) == "center") {
        x += (limit - text->width) * 0.5f;
    }
    else if (std::string(alignment) == "right") {
        x += limit - text->width;
    }
    else if (std::string(alignment) != "left" && std::string(alignment) != "justify") {
        lua_pop(L, 1);
        return luaL_argerror(L, 5, "alignment must be 'left', 'center', 'right', or 'justify'");
    }
    if (!graphics_draw_texture(text->texture, x, y,
        text->width, text->height)) {
        lua_pop(L, 1);
        return luaL_error(L, "could not print text: graphics frame is not active");
    }
    lua_pop(L, 1);
    return 0;
}

int l_get_graphics_stats(lua_State* L) {
    lua_createtable(L, 0, 1);
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "texturememory");
    return 1;
}

void register_metatable(lua_State* L, const char* name, lua_CFunction index,
    lua_CFunction newindex, lua_CFunction gc,
    const luaL_Reg* methods) {
    luaL_newmetatable(L, name);
    lua_pushcfunction(L, index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, newindex);
    lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, gc);
    lua_setfield(L, -2, "__gc");
    lua_newtable(L);
    luaL_setfuncs(L, methods, 0);
    lua_setfield(L, -2, "__methods");
    lua_pop(L, 1);
}

const luaL_Reg imageMethods[] = {
    { "draw", image_draw },
    { "destroy", image_destroy },
    { "setPosition", image_set_position },
    { "getPosition", image_get_position },
    { "getWidth", image_get_width },
    { "getHeight", image_get_height },
    { "getId", image_get_id },
    { nullptr, nullptr }
};

const luaL_Reg textMethods[] = {
    { "draw", text_draw },
    { "destroy", text_destroy },
    { "setPosition", text_set_position },
    { "getPosition", text_get_position },
    { "getWidth", text_get_width },
    { "getHeight", text_get_height },
    { "getId", text_get_id },
    { "setText", text_set_text },
    { nullptr, nullptr }
};

const luaL_Reg fontMethods[] = {
    { "getWidth", l_font_get_width },
    { "getHeight", l_font_get_height },
    { nullptr, nullptr }
};

const luaL_Reg screenBufferMethods[] = {
    { "draw", screen_buffer_draw },
    { "renderTo", screen_buffer_render_to },
    { "getImageData", screen_buffer_get_image_data },
    { "destroy", screen_buffer_destroy },
    { "getWidth", screen_buffer_get_width },
    { "getHeight", screen_buffer_get_height },
    { "getId", screen_buffer_get_id },
    { nullptr, nullptr }
};

const luaL_Reg imageDataMethods[] = {
    { "isReady", image_data_is_ready },
    { "getWidth", image_data_get_width },
    { "getHeight", image_data_get_height },
    { "getPixel", image_data_get_pixel },
    { "setPixel", image_data_set_pixel },
    { nullptr, nullptr }
};

const luaL_Reg graphicsObjectFunctions[] = {
    { "draw", l_graphics_draw },
    { "newScreenBuffer", l_new_screen_buffer },
    { "createFont", l_create_font },
    { "getFont", l_get_font },
    { "setFont", l_set_font },
    { "print", l_print },
    { "printf", l_printf },
    { "getStats", l_get_graphics_stats },
    { nullptr, nullptr }
};

} // namespace

void register_graphics_objects(lua_State* L) {
    register_metatable(L, imageMetatable, image_index, image_newindex, image_gc, imageMethods);
    register_metatable(L, textMetatable, text_index, text_newindex, text_gc, textMethods);
    register_metatable(L, screenBufferMetatable, screen_buffer_index,
        screen_buffer_newindex, screen_buffer_gc, screenBufferMethods);
    register_metatable(L, imageDataMetatable, image_data_index,
        image_data_newindex, image_data_gc, imageDataMethods);
    luaL_newmetatable(L, fontMetatable);
    lua_pushcfunction(L, font_index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, font_gc);
    lua_setfield(L, -2, "__gc");
    lua_newtable(L);
    luaL_setfuncs(L, fontMethods, 0);
    lua_setfield(L, -2, "__methods");
    lua_pop(L, 1);

    lua_getglobal(L, "onyx");
    lua_pushcfunction(L, l_load_image);
    lua_setfield(L, -2, "loadImage");
    lua_pushcfunction(L, l_new_text);
    lua_setfield(L, -2, "newText");
    lua_pop(L, 1);
    lua_getglobal(L, "onyx");
    lua_getfield(L, -1, "graphics");
    luaL_setfuncs(L, graphicsObjectFunctions, 0);
    lua_pop(L, 2);
}

void graphics_objects_process_frame(uint32_t frameNumber) {
    auto iterator = pendingImageData.begin();
    while (iterator != pendingImageData.end()) {
        if (frameNumber >= (*iterator)->readyFrame) {
            (*iterator)->ready = true;
            if (bgfx::isValid((*iterator)->readbackTexture)) {
                bgfx::destroy((*iterator)->readbackTexture);
                (*iterator)->readbackTexture = BGFX_INVALID_HANDLE;
            }
            iterator = pendingImageData.erase(iterator);
        }
        else {
            ++iterator;
        }
    }
}

void graphics_objects_shutdown() {
    for (const auto& storage : pendingImageData) {
        if (bgfx::isValid(storage->readbackTexture)) {
            bgfx::destroy(storage->readbackTexture);
            storage->readbackTexture = BGFX_INVALID_HANDLE;
        }
    }
    pendingImageData.clear();
}
