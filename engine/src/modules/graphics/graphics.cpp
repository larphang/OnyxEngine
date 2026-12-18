#include "graphics.hpp"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <utility>
#include <vector>

#include <SDL3_ttf/SDL_ttf.h>
#include <bx/math.h>
extern "C" {
#include "lua_compat.hpp"
}

#include "engine.hpp"
#include "modules/filesystem/filesystem.hpp"
#include "modules/graphics/graphics_objects.hpp"
#include "modules/input/input.hpp"
#include "modules/state/state.hpp"

namespace {

constexpr bgfx::ViewId clearView = 0;
constexpr bgfx::ViewId readbackView = 253;
constexpr bgfx::ViewId drawView = 255;

struct Vertex {
    float x;
    float y;
    float z;
    float u;
    float v;
    uint32_t color;
};

SDL_Window* window = nullptr;
TTF_Font* debugFont = nullptr;
bgfx::ProgramHandle colorProgram = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle textureProgram = BGFX_INVALID_HANDLE;
bgfx::UniformHandle textureSampler = BGFX_INVALID_HANDLE;
bgfx::VertexLayout vertexLayout;
int framebufferWidth = 0;
int framebufferHeight = 0;
bgfx::ViewId activeDrawView = drawView;
bgfx::ViewId nextScreenBufferView = 1;
float globalPadding = 0.0f;
std::filesystem::path assetRoot;
bool ttfInitialized = false;
bool bgfxInitialized = false;
bool frameActive = false;
bool displayRefreshErrorLogged = false;
GraphicsColor currentDrawColor;
bgfx::FrameBufferHandle activeScreenBuffer = BGFX_INVALID_HANDLE;

struct GraphicsTransform {
    float a = 1.0f;
    float b = 0.0f;
    float c = 0.0f;
    float d = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
};

struct GraphicsViewport {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
    int windowWidth = 0;
    int windowHeight = 0;
    int logicalWidth = 0;
    int logicalHeight = 0;
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    float originX = 0.0f;
    float originY = 0.0f;
};

GraphicsTransform currentTransform;
std::vector<GraphicsTransform> transformStack;
GraphicsColor savedDrawColor;
GraphicsTransform savedScreenBufferTransform;
std::vector<GraphicsTransform> savedScreenBufferTransformStack;
GraphicsViewport activeViewport;

class GraphicsCallback final : public bgfx::CallbackI {
public:
    void fatal(const char* filePath, uint16_t line, bgfx::Fatal::Enum code,
        const char* message) override {
        std::cerr << "[bgfx:fatal] " << filePath << ":" << line << " ("
            << static_cast<int>(code) << "): " << message << "\n";
    }

    void traceVargs(const char* filePath, uint16_t line, const char* format,
        va_list args) override {
        char message[2048];
        std::vsnprintf(message, sizeof(message), format, args);
        if (std::strstr(message, "WARN") || std::strstr(message, "ERROR")
            || std::strstr(message, "FATAL")) {
            std::cerr << "[bgfx] " << filePath << ":" << line << ": " << message;
        }
    }

    void profilerBegin(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerBeginLiteral(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerEnd() override {}
    uint32_t cacheReadSize(uint64_t) override { return 0; }
    bool cacheRead(uint64_t, void*, uint32_t) override { return false; }
    void cacheWrite(uint64_t, const void*, uint32_t) override {}
    void screenShot(const char*, uint32_t, uint32_t, uint32_t,
        const void*, uint32_t, bool) override {
    }
    void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, bool) override {}
    void captureEnd() override {}
    void captureFrame(const void*, uint32_t) override {}
};

GraphicsCallback bgfxCallback;

uint32_t pack_color(const GraphicsColor& color) {
    return static_cast<uint32_t>(color.r)
        | (static_cast<uint32_t>(color.g) << 8)
        | (static_cast<uint32_t>(color.b) << 16)
        | (static_cast<uint32_t>(color.a) << 24);
}

bgfx::ShaderHandle load_shader(const std::filesystem::path& shaderPath) {
    std::ifstream file(shaderPath, std::ios::binary | std::ios::ate);
    if (!file) {
        std::cerr << "[onyx.graphics] Could not open shader: " << shaderPath.string() << "\n";
        return BGFX_INVALID_HANDLE;
    }

    const std::streamsize size = file.tellg();
    if (size <= 0) {
        std::cerr << "[onyx.graphics] Shader is empty: " << shaderPath.string() << "\n";
        return BGFX_INVALID_HANDLE;
    }
    file.seekg(0, std::ios::beg);
    std::vector<char> bytes(static_cast<size_t>(size));
    if (file.read(bytes.data(), size).gcount() != size) {
        std::cerr << "[onyx.graphics] Could not read shader: " << shaderPath.string() << "\n";
        return BGFX_INVALID_HANDLE;
    }
    return bgfx::createShader(bgfx::copy(bytes.data(), static_cast<uint32_t>(bytes.size())));
}

bgfx::ProgramHandle load_program(const std::filesystem::path& vertexPath,
    const std::filesystem::path& fragmentPath) {
    bgfx::ShaderHandle vertexShader = load_shader(vertexPath);
    if (!bgfx::isValid(vertexShader)) return BGFX_INVALID_HANDLE;
    bgfx::ShaderHandle fragmentShader = load_shader(fragmentPath);
    if (!bgfx::isValid(fragmentShader)) {
        bgfx::destroy(vertexShader);
        return BGFX_INVALID_HANDLE;
    }
    return bgfx::createProgram(vertexShader, fragmentShader, true);
}

bgfx::RendererType::Enum renderer_type(const std::string& preference) {
    std::string name = preference;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
        });
    if (name == "auto") return bgfx::RendererType::Count;
    if (name == "dx" || name == "dx12" || name == "direct3d12") {
        return bgfx::RendererType::Direct3D12;
    }
    if (name == "dx11" || name == "direct3d11") {
        return bgfx::RendererType::Direct3D11;
    }
    if (name == "vulkan") return bgfx::RendererType::Vulkan;
    if (name == "gl" || name == "opengl") return bgfx::RendererType::OpenGL;
    if (name == "metal") return bgfx::RendererType::Metal;
    return bgfx::RendererType::Noop;
}

std::string renderer_shader_suffix(bgfx::RendererType::Enum renderer) {
    switch (renderer) {
    case bgfx::RendererType::Direct3D11: return "dxbc";
    case bgfx::RendererType::Direct3D12: return "dxbc";
    case bgfx::RendererType::Metal: return "metal";
    case bgfx::RendererType::OpenGL: return "glsl";
    case bgfx::RendererType::Vulkan: return "spirv";
    default: return {};
    }
}

bool shader_compiler_settings(bgfx::RendererType::Enum renderer,
    std::string& platform, std::string& profile) {
#if defined(_WIN32)
    platform = "windows";
#elif defined(__APPLE__)
    platform = "osx";
#else
    platform = "linux";
#endif

    switch (renderer) {
    case bgfx::RendererType::Direct3D11: profile = "s_5_0"; return true;
    case bgfx::RendererType::Direct3D12: profile = "s_5_0"; return true;
    case bgfx::RendererType::Metal: profile = "metal"; return true;
    case bgfx::RendererType::OpenGL: profile = "140"; return true;
    case bgfx::RendererType::Vulkan: profile = "spirv"; return true;
    default: return false;
    }
}

bool needs_shader_recompile(const std::filesystem::path& output,
    const std::vector<std::filesystem::path>& inputs,
    std::string& error) {
    std::error_code ec;
    const bool outputExists = std::filesystem::exists(output, ec);
    if (ec) {
        error = "could not inspect shader cache: " + ec.message();
        return false;
    }
    if (!outputExists) return true;
    const auto outputTime = std::filesystem::last_write_time(output, ec);
    if (ec) {
        error = "could not read shader cache timestamp: " + ec.message();
        return false;
    }
    for (const auto& input : inputs) {
        const auto inputTime = std::filesystem::last_write_time(input, ec);
        if (ec) {
            error = "could not read shader input timestamp for " + input.string()
                + ": " + ec.message();
            return false;
        }
        if (inputTime > outputTime) return true;
    }
    return false;
}

bool compile_shader_stage(const std::filesystem::path& compiler,
    const std::filesystem::path& source,
    const std::filesystem::path& output,
    const std::filesystem::path& varyingDefinition,
    const std::filesystem::path& bgfxIncludeDirectory,
    const std::filesystem::path& gameShaderDirectory,
    const std::string& stage,
    const std::string& platform,
    const std::string& profile,
    std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(output.parent_path(), ec);
    if (ec) {
        error = "could not create shader cache directory: " + ec.message();
        return false;
    }

    std::vector<std::string> arguments = {
        compiler.string(), "-f", source.string(), "-o", output.string(),
        "--type", stage, "--platform", platform, "-p", profile,
        "--varyingdef", varyingDefinition.string(),
        "-i", bgfxIncludeDirectory.string(),
        "-i", gameShaderDirectory.string()
    };
    std::vector<const char*> argumentPointers;
    argumentPointers.reserve(arguments.size() + 1);
    for (const std::string& argument : arguments) {
        argumentPointers.push_back(argument.c_str());
    }
    argumentPointers.push_back(nullptr);

    SDL_Process* process = SDL_CreateProcess(argumentPointers.data(), false);
    if (!process) {
        error = "could not start shader compiler '" + compiler.string()
            + "': " + SDL_GetError();
        return false;
    }
    int exitCode = -1;
    const bool waited = SDL_WaitProcess(process, true, &exitCode);
    SDL_DestroyProcess(process);
    if (!waited) {
        error = "could not wait for shader compiler: " + std::string(SDL_GetError());
        return false;
    }
    if (exitCode != 0 || !std::filesystem::exists(output)) {
        error = "shader compiler failed for " + source.string()
            + " (exit code " + std::to_string(exitCode) + ")";
        return false;
    }
    return true;
}

bool compile_shader_pair(const std::string& name, const std::string& suffix,
    std::filesystem::path& cacheDirectory, std::string& error) {
    std::string platform;
    std::string profile;
    const bgfx::RendererType::Enum renderer = bgfx::getRendererType();
    if (!shader_compiler_settings(renderer, platform, profile)) {
        error = "shader compilation is not supported for renderer "
            + std::string(bgfx::getRendererName(renderer));
        return false;
    }

    const char* basePath = SDL_GetBasePath();
    const std::filesystem::path executableDirectory =
        basePath ? std::filesystem::path(basePath) : std::filesystem::current_path();
    SDL_free(const_cast<char*>(basePath));
#if defined(_WIN32)
    const std::filesystem::path compiler = executableDirectory / "shaderc.exe";
#else
    const std::filesystem::path compiler = executableDirectory / "shaderc";
#endif
    const std::filesystem::path gameShaderDirectory = assetRoot / "shaders";
    const std::filesystem::path vertexSource = gameShaderDirectory / ("vs_" + name + ".sc");
    const std::filesystem::path fragmentSource = gameShaderDirectory / ("fs_" + name + ".sc");
    const std::filesystem::path customVaryingDefinition =
        gameShaderDirectory / "varying.def.sc";
    const std::filesystem::path varyingDefinition =
        std::filesystem::exists(customVaryingDefinition)
        ? customVaryingDefinition
        : executableDirectory / "shaders" / "varying.def.sc";
    const std::filesystem::path bgfxIncludeDirectory =
        executableDirectory / "shaders" / "include";

    if (!std::filesystem::exists(compiler)) {
        error = "shader compiler is missing: " + compiler.string();
        return false;
    }
    if (!std::filesystem::exists(varyingDefinition)) {
        error = "shader varying definition is missing: " + varyingDefinition.string();
        return false;
    }
    if (!std::filesystem::exists(bgfxIncludeDirectory / "bgfx_shader.sh")) {
        error = "bgfx shader include is missing: "
            + (bgfxIncludeDirectory / "bgfx_shader.sh").string();
        return false;
    }

    std::filesystem::path saveDirectory;
    if (!filesystem_get_save_directory(saveDirectory, error)) return false;
    cacheDirectory = saveDirectory / "shader-cache" / suffix;

    std::vector<std::filesystem::path> inputs = {
        varyingDefinition, compiler, bgfxIncludeDirectory / "bgfx_shader.sh"
    };
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(gameShaderDirectory, ec), end;
        !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec) && !ec) inputs.push_back(it->path());
    }
    if (ec) {
        error = "could not inspect game shader sources: " + ec.message();
        return false;
    }

    const std::filesystem::path vertexOutput = cacheDirectory / ("vs_" + name + "_" + suffix + ".bin");
    const std::filesystem::path fragmentOutput = cacheDirectory / ("fs_" + name + "_" + suffix + ".bin");
    const auto compileStage = [&](const std::string& stage,
        const std::filesystem::path& source,
        const std::filesystem::path& output) {
            if (!std::filesystem::exists(source)) {
                error = "shader source is missing: " + source.string();
                return false;
            }
            const bool stale = needs_shader_recompile(output, inputs, error);
            if (!error.empty()) return false;
            return !stale || compile_shader_stage(
                compiler, source, output, varyingDefinition, bgfxIncludeDirectory,
                gameShaderDirectory, stage, platform, profile, error);
        };
    if (!compileStage("vertex", vertexSource, vertexOutput)
        || !compileStage("fragment", fragmentSource, fragmentOutput)) {
        return false;
    }
    return true;
}

bool initialize_bgfx(SDL_Window* sdlWindow, const GraphicsConfig& config) {
    SDL_PropertiesID properties = SDL_GetWindowProperties(sdlWindow);
    if (!properties) {
        std::cerr << "[onyx.graphics] Could not access SDL window properties: "
            << SDL_GetError() << "\n";
        return false;
    }

    bgfx::PlatformData platformData;
#if defined(_WIN32)
    platformData.nwh = SDL_GetPointerProperty(
        properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
    platformData.nwh = SDL_GetPointerProperty(
        properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#elif defined(__linux__)
    platformData.ndt = SDL_GetPointerProperty(
        properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    if (platformData.ndt) {
        platformData.nwh = reinterpret_cast<void*>(static_cast<uintptr_t>(
            SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)));
    }
    else {
        platformData.ndt = SDL_GetPointerProperty(
            properties, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
        platformData.nwh = SDL_GetPointerProperty(
            properties, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
        platformData.type = bgfx::NativeWindowHandleType::Wayland;
    }
#else
    std::cerr << "[onyx.graphics] bgfx window integration is not configured for this platform\n";
    return false;
#endif

    if (!platformData.nwh) {
        std::cerr << "[onyx.graphics] SDL did not provide a native window handle for bgfx\n";
        return false;
    }

    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(sdlWindow, &width, &height) || width <= 0 || height <= 0) {
        std::cerr << "[onyx.graphics] Could not determine the window pixel size: "
            << SDL_GetError() << "\n";
        return false;
    }

    bgfx::Init init;
    init.platformData = platformData;
    init.type = renderer_type(config.renderer);
    if (init.type == bgfx::RendererType::Noop) {
        std::cerr << "[onyx.graphics] unknown renderer preference '" << config.renderer
            << "' (expected auto, direct3d12, direct3d11, vulkan, opengl, or metal)\n";
        return false;
    }
    init.resolution.width = static_cast<uint32_t>(width);
    init.resolution.height = static_cast<uint32_t>(height);
    init.resolution.reset = config.vsync ? BGFX_RESET_VSYNC : BGFX_RESET_NONE;
    init.callback = &bgfxCallback;
    init.debug = false;
    const bgfx::RendererType::Enum requestedRenderer = init.type;
    if (!bgfx::init(init)) {
        if (requestedRenderer == bgfx::RendererType::Count) {
            std::cerr << "[onyx.graphics] bgfx initialization failed\n";
            return false;
        }
        init.type = bgfx::RendererType::Count;
        if (!bgfx::init(init)) {
            std::cerr << "[onyx.graphics] bgfx initialization failed\n";
            return false;
        }
    }

    bgfxInitialized = true;
    const bgfx::RendererType::Enum activeRenderer = bgfx::getRendererType();
    if (requestedRenderer != bgfx::RendererType::Count
        && activeRenderer != requestedRenderer) {
        std::cerr << "[onyx.graphics] preferred renderer '"
            << bgfx::getRendererName(requestedRenderer) << "' is unavailable; using "
            << bgfx::getRendererName(activeRenderer) << "\n";
    }
    const std::string shaderSuffix = renderer_shader_suffix(activeRenderer);
    if (shaderSuffix.empty()) {
        std::cerr << "[onyx.graphics] no shader binaries are configured for renderer "
            << bgfx::getRendererName(activeRenderer) << "\n";
        return false;
    }
    framebufferWidth = width;
    framebufferHeight = height;

    const char* basePath = SDL_GetBasePath();
    const std::filesystem::path runtimeShaderDirectory =
        (basePath ? std::filesystem::path(basePath) : std::filesystem::current_path())
        / "shaders";
    colorProgram = load_program(
        runtimeShaderDirectory / ("vs_2d_" + shaderSuffix + ".bin"),
        runtimeShaderDirectory / ("fs_2d_" + shaderSuffix + ".bin"));
    textureProgram = load_program(
        runtimeShaderDirectory / ("vs_texture_" + shaderSuffix + ".bin"),
        runtimeShaderDirectory / ("fs_texture_" + shaderSuffix + ".bin"));
    if (!bgfx::isValid(colorProgram) || !bgfx::isValid(textureProgram)) {
        return false;
    }

    textureSampler = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);
    vertexLayout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    return bgfx::isValid(textureSampler);
}

std::string key_name(SDL_Keycode key) {
    const char* name = SDL_GetKeyName(key);
    std::string result = name ? name : "";
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
        });

    if (key == SDLK_SPACE) return "space";
    if (key == SDLK_ESCAPE) return "escape";
    if (key == SDLK_RETURN) return "return";
    if (key == SDLK_BACKSPACE) return "backspace";
    if (key == SDLK_TAB) return "tab";
    return result;
}

bool draw_quad(float x, float y, float width, float height,
    float u0, float v0, float u1, float v1,
    const GraphicsColor& color, bgfx::TextureHandle texture,
    bgfx::ProgramHandle program = BGFX_INVALID_HANDLE,
    float rotation = 0.0f, float originX = 0.0f,
    float originY = 0.0f) {
    if (!frameActive) return false;
    if (width == 0.0f || height == 0.0f) return true;
    if (bgfx::getAvailTransientVertexBuffer(4, vertexLayout) < 4 ||
        bgfx::getAvailTransientIndexBuffer(6) < 6) {
        std::cerr << "[onyx.graphics] bgfx transient buffers exhausted\n";
        return false;
    }

    const uint32_t packedColor = pack_color(color);
    const float cosine = std::cos(rotation);
    const float sine = std::sin(rotation);
    const auto point = [=](float localX, float localY) {
        const float relativeX = localX - originX;
        const float relativeY = localY - originY;
        const float localPointX =
            x + originX + relativeX * cosine - relativeY * sine;
        const float localPointY =
            y + originY + relativeX * sine + relativeY * cosine;
        return std::pair<float, float>(
            currentTransform.a * localPointX + currentTransform.c * localPointY
            + currentTransform.x,
            currentTransform.b * localPointX + currentTransform.d * localPointY
            + currentTransform.y);
        };
    const auto topLeft = point(0.0f, 0.0f);
    const auto topRight = point(width, 0.0f);
    const auto bottomRight = point(width, height);
    const auto bottomLeft = point(0.0f, height);
    const Vertex vertices[] = {
        { topLeft.first,     topLeft.second,     0.0f, u0, v0, packedColor },
        { topRight.first,    topRight.second,    0.0f, u1, v0, packedColor },
        { bottomRight.first, bottomRight.second, 0.0f, u1, v1, packedColor },
        { bottomLeft.first,  bottomLeft.second,  0.0f, u0, v1, packedColor }
    };
    const uint16_t indices[] = { 0, 1, 2, 0, 2, 3 };
    bgfx::TransientVertexBuffer vertexBuffer;
    bgfx::TransientIndexBuffer indexBuffer;
    bgfx::allocTransientVertexBuffer(&vertexBuffer, 4, vertexLayout);
    bgfx::allocTransientIndexBuffer(&indexBuffer, 6);
    std::memcpy(vertexBuffer.data, vertices, sizeof(vertices));
    std::memcpy(indexBuffer.data, indices, sizeof(indices));

    bgfx::setVertexBuffer(0, &vertexBuffer);
    bgfx::setIndexBuffer(&indexBuffer);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_ALPHA);
    if (bgfx::isValid(texture)) {
        bgfx::setTexture(0, textureSampler, texture);
        bgfx::submit(activeDrawView, bgfx::isValid(program) ? program : textureProgram);
    }
    else {
        bgfx::submit(activeDrawView, bgfx::isValid(program) ? program : colorProgram);
    }
    return true;
}

void update_viewport(int pixelWidth, int pixelHeight,
    int windowWidth, int windowHeight) {
    activeViewport = {};
    activeViewport.pixelWidth = pixelWidth;
    activeViewport.pixelHeight = pixelHeight;
    activeViewport.windowWidth = windowWidth;
    activeViewport.windowHeight = windowHeight;
    activeViewport.logicalWidth = gGraphicsConfig.width;
    activeViewport.logicalHeight = gGraphicsConfig.height;
    activeViewport.width = pixelWidth;
    activeViewport.height = pixelHeight;

    switch (gGraphicsConfig.scaleMode) {
    case GraphicsScaleMode::Stretch:
        activeViewport.scaleX = static_cast<float>(pixelWidth) / gGraphicsConfig.width;
        activeViewport.scaleY = static_cast<float>(pixelHeight) / gGraphicsConfig.height;
        break;
    case GraphicsScaleMode::Letterbox: {
        const float scale = std::min(
            static_cast<float>(pixelWidth) / gGraphicsConfig.width,
            static_cast<float>(pixelHeight) / gGraphicsConfig.height);
        activeViewport.width = std::max(
            1, static_cast<int>(gGraphicsConfig.width * scale));
        activeViewport.height = std::max(
            1, static_cast<int>(gGraphicsConfig.height * scale));
        activeViewport.x = (pixelWidth - activeViewport.width) / 2;
        activeViewport.y = (pixelHeight - activeViewport.height) / 2;
        activeViewport.scaleX = static_cast<float>(activeViewport.width)
            / gGraphicsConfig.width;
        activeViewport.scaleY = static_cast<float>(activeViewport.height)
            / gGraphicsConfig.height;
        break;
    }
    case GraphicsScaleMode::None:
        activeViewport.originX = (gGraphicsConfig.width - pixelWidth) * 0.5f;
        activeViewport.originY = (gGraphicsConfig.height - pixelHeight) * 0.5f;
        break;
    case GraphicsScaleMode::Window:
        activeViewport.logicalWidth = windowWidth;
        activeViewport.logicalHeight = windowHeight;
        activeViewport.scaleX = static_cast<float>(pixelWidth) / windowWidth;
        activeViewport.scaleY = static_cast<float>(pixelHeight) / windowHeight;
        break;
    }
}

bool refresh_viewport() {
    int pixelWidth = 0;
    int pixelHeight = 0;
    if (!window || !SDL_GetWindowSizeInPixels(window, &pixelWidth, &pixelHeight)
        || pixelWidth <= 0 || pixelHeight <= 0) {
        return false;
    }

    int windowWidth = 0;
    int windowHeight = 0;
    if (!SDL_GetWindowSize(window, &windowWidth, &windowHeight)
        || windowWidth <= 0 || windowHeight <= 0) {
        windowWidth = pixelWidth;
        windowHeight = pixelHeight;
    }
    update_viewport(pixelWidth, pixelHeight, windowWidth, windowHeight);
    return true;
}

} // namespace

GraphicsConfig gGraphicsConfig;

bool init_graphics(const GraphicsConfig& config) {
    gGraphicsConfig = config;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        std::cerr << "[onyx.graphics] SDL_Init failed: " << SDL_GetError() << "\n";
        return false;
    }

    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (config.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
    window = SDL_CreateWindow(config.title.c_str(), config.width, config.height, flags);
    if (!window) {
        std::cerr << "[onyx.graphics] SDL_CreateWindow failed: " << SDL_GetError() << "\n";
        SDL_Quit();
        return false;
    }

    if (!TTF_Init()) {
        std::cerr << "[onyx.graphics] TTF_Init failed: " << SDL_GetError() << "\n";
        shutdown_graphics();
        return false;
    }
    ttfInitialized = true;

    if (config.debug) {
        for (const char* path : {
                 "C:/Windows/Fonts/consola.ttf",
                 "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
                 "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf" }) {
            if (std::filesystem::exists(path)) {
                debugFont = TTF_OpenFont(path, 14.0f);
                if (debugFont) break;
            }
        }
        if (!debugFont) {
            std::cerr << "[onyx.graphics] Could not open a font for the debug overlay: "
                << SDL_GetError() << "\n";
            shutdown_graphics();
            return false;
        }
    }

    if (!initialize_bgfx(window, config)) {
        shutdown_graphics();
        return false;
    }

    if (!refresh_viewport()) {
        std::cerr << "[onyx.graphics] Could not determine the initial window size: "
            << SDL_GetError() << "\n";
        shutdown_graphics();
        return false;
    }

    std::cout << "[onyx.graphics] initialized with bgfx ("
        << bgfx::getRendererName(bgfx::getRendererType()) << ")\n";
    return true;
}

void shutdown_graphics() {
    frameActive = false;
    if (debugFont) {
        TTF_CloseFont(debugFont);
        debugFont = nullptr;
    }
    if (bgfxInitialized) {
        if (bgfx::isValid(textureSampler)) bgfx::destroy(textureSampler);
        if (bgfx::isValid(colorProgram)) bgfx::destroy(colorProgram);
        if (bgfx::isValid(textureProgram)) bgfx::destroy(textureProgram);
        graphics_objects_shutdown();
        bgfx::shutdown();
        textureSampler = BGFX_INVALID_HANDLE;
        colorProgram = BGFX_INVALID_HANDLE;
        textureProgram = BGFX_INVALID_HANDLE;
        bgfxInitialized = false;
    }
    activeDrawView = drawView;
    nextScreenBufferView = 1;
    activeScreenBuffer = BGFX_INVALID_HANDLE;
    if (window) {
        SDL_DestroyWindow(window);
        window = nullptr;
    }
    if (ttfInitialized) {
        TTF_Quit();
        ttfInitialized = false;
    }
    SDL_Quit();
}

void graphics_pump_events(lua_State* L) {
    refresh_viewport();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        input_process_event(event);

        if (event.type == SDL_EVENT_QUIT
            || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            gEngine.requestQuit();
        }
        else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            const std::string key = key_name(event.key.key);
            gEngine.callOnyxWithString("keypressed", key.c_str());
            dispatch_state_callback(L, "keypressed", key.c_str());
        }
        else if (event.type == SDL_EVENT_KEY_UP) {
            const std::string key = key_name(event.key.key);
            gEngine.callOnyxWithString("keyreleased", key.c_str());
            dispatch_state_callback(L, "keyreleased", key.c_str());
        }
    }
}

void graphics_begin_frame() {
    if (!bgfxInitialized || !window) return;
    graphics_transform_reset();
    activeDrawView = drawView;
    nextScreenBufferView = 1;
    activeScreenBuffer = BGFX_INVALID_HANDLE;

    if (!refresh_viewport()) {
        frameActive = false;
        return;
    }
    const int width = activeViewport.pixelWidth;
    const int height = activeViewport.pixelHeight;
    if (width != framebufferWidth || height != framebufferHeight) {
        bgfx::reset(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
            gGraphicsConfig.vsync ? BGFX_RESET_VSYNC : BGFX_RESET_NONE);
        framebufferWidth = width;
        framebufferHeight = height;
    }

    bgfx::setViewRect(clearView, 0, 0,
        static_cast<uint16_t>(width), static_cast<uint16_t>(height));
    bgfx::setViewFrameBuffer(clearView, BGFX_INVALID_HANDLE);
    bgfx::setViewClear(clearView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x303030ff);
    bgfx::touch(clearView);

    bgfx::setViewFrameBuffer(drawView, BGFX_INVALID_HANDLE);
    bgfx::setViewRect(drawView, static_cast<uint16_t>(activeViewport.x),
        static_cast<uint16_t>(activeViewport.y),
        static_cast<uint16_t>(activeViewport.width),
        static_cast<uint16_t>(activeViewport.height));
    float projection[16];
    const float projectionLeft = activeViewport.originX;
    const float projectionRight = projectionLeft
        + static_cast<float>(gGraphicsConfig.scaleMode == GraphicsScaleMode::None
            ? width : activeViewport.logicalWidth);
    const float projectionTop = activeViewport.originY;
    const float projectionBottom = projectionTop
        + static_cast<float>(gGraphicsConfig.scaleMode == GraphicsScaleMode::None
            ? height : activeViewport.logicalHeight);
    bx::mtxOrtho(projection, projectionLeft, projectionRight,
        projectionBottom, projectionTop,
        0.0f, 100.0f, 0.0f, bgfx::getCaps()->homogeneousDepth);
    bgfx::setViewTransform(drawView, nullptr, projection);
    frameActive = true;
}

bool graphics_begin_screen_buffer(bgfx::FrameBufferHandle framebuffer,
    int width, int height, std::string& error) {
    if (!frameActive) {
        error = "graphics frame is not active";
        return false;
    }
    if (!bgfx::isValid(framebuffer)) {
        error = "screen buffer has been destroyed";
        return false;
    }
    if (bgfx::isValid(activeScreenBuffer)) {
        error = "screen buffer render callbacks cannot be nested";
        return false;
    }
    if (nextScreenBufferView >= readbackView) {
        error = "too many screen buffer render passes in one frame";
        return false;
    }

    savedScreenBufferTransform = currentTransform;
    savedScreenBufferTransformStack.swap(transformStack);
    savedDrawColor = currentDrawColor;
    currentTransform = GraphicsTransform{};
    currentDrawColor = GraphicsColor{};
    activeScreenBuffer = framebuffer;
    activeDrawView = nextScreenBufferView++;

    bgfx::setViewName(activeDrawView, "Onyx Screen Buffer");
    bgfx::setViewMode(activeDrawView, bgfx::ViewMode::Sequential);
    bgfx::setViewFrameBuffer(activeDrawView, framebuffer);
    bgfx::setViewRect(activeDrawView, 0, 0,
        static_cast<uint16_t>(width), static_cast<uint16_t>(height));
    bgfx::setViewClear(activeDrawView, BGFX_CLEAR_COLOR, 0x00000000);
    bgfx::touch(activeDrawView);
    float projection[16];
    bx::mtxOrtho(projection, 0.0f, static_cast<float>(width),
        static_cast<float>(height), 0.0f,
        0.0f, 100.0f, 0.0f, bgfx::getCaps()->homogeneousDepth);
    bgfx::setViewTransform(activeDrawView, nullptr, projection);
    return true;
}

void graphics_end_screen_buffer() {
    if (!bgfx::isValid(activeScreenBuffer)) return;
    activeScreenBuffer = BGFX_INVALID_HANDLE;
    activeDrawView = drawView;
    currentTransform = savedScreenBufferTransform;
    transformStack.clear();
    transformStack.swap(savedScreenBufferTransformStack);
    currentDrawColor = savedDrawColor;
}

void graphics_blit_to_readback(bgfx::TextureHandle source,
    bgfx::TextureHandle destination) {
    bgfx::setViewName(readbackView, "Onyx Screen Buffer Readback");
    bgfx::blit(readbackView, destination, 0, 0, source);
}

bool graphics_is_screen_buffer_active(bgfx::FrameBufferHandle framebuffer) {
    return bgfx::isValid(activeScreenBuffer)
        && activeScreenBuffer.idx == framebuffer.idx;
}

void graphics_destroy_screen_buffer(bgfx::FrameBufferHandle framebuffer) {
    if (bgfxInitialized && bgfx::isValid(framebuffer)) {
        bgfx::destroy(framebuffer);
    }
}

void graphics_map_window_to_game(float windowX, float windowY,
    float& gameX, float& gameY) {
    if (activeViewport.pixelWidth <= 0 || activeViewport.windowWidth <= 0) {
        gameX = windowX;
        gameY = windowY;
        return;
    }
    const float pixelX = windowX * activeViewport.pixelWidth
        / activeViewport.windowWidth;
    const float pixelY = windowY * activeViewport.pixelHeight
        / activeViewport.windowHeight;
    gameX = (pixelX - activeViewport.x) / activeViewport.scaleX
        + activeViewport.originX;
    gameY = (pixelY - activeViewport.y) / activeViewport.scaleY
        + activeViewport.originY;
}

void graphics_end_frame(lua_State* L, double dps, double ups, int luaMemoryKb) {
    if (!bgfxInitialized) return;

    if (frameActive && gGraphicsConfig.debug) {
        std::ostringstream line;
        line << "DPS: " << static_cast<int>(dps) << "  UPS: "
            << static_cast<int>(ups) << "  Lua: " << luaMemoryKb << " KB";
        graphics_draw_debug_text(line.str(), 8.0f, 8.0f);

        lua_getglobal(L, "onyx");
        lua_getfield(L, -1, "system");
        lua_getfield(L, -1, "_debugInfo");
        if (lua_istable(L, -1)) {
            int row = 1;
            lua_pushnil(L);
            while (lua_next(L, -2) != 0) {
                const char* name = lua_tostring(L, -2);
                const char* value = luaL_tolstring(L, -1, nullptr);
                if (name && value) {
                    graphics_draw_debug_text(
                        std::string(name) + ": " + value, 8.0f, 20.0f + row * 16.0f);
                    ++row;
                }
                lua_pop(L, 2);
            }
        }
        lua_pop(L, 3);
    }

    graphics_objects_process_frame(bgfx::frame());
    frameActive = false;
}

double graphics_get_refresh_rate() {
    if (!bgfxInitialized || !window || !gGraphicsConfig.vsync) return 0.0;
    const SDL_DisplayID displayId = SDL_GetDisplayForWindow(window);
    const SDL_DisplayMode* displayMode = displayId != 0
        ? SDL_GetCurrentDisplayMode(displayId)
        : nullptr;
    if (!displayMode || !std::isfinite(displayMode->refresh_rate)
        || displayMode->refresh_rate <= 0.0f) {
        if (!displayRefreshErrorLogged) {
            std::cerr << "[onyx.graphics] Could not determine display refresh rate for frame pacing: "
                << SDL_GetError() << "\n";
            displayRefreshErrorLogged = true;
        }
        return 0.0;
    }

    displayRefreshErrorLogged = false;
    return displayMode->refresh_rate;
}

bool graphics_draw_rectangle(float x, float y, float width, float height,
    const GraphicsColor& color, bool outline) {
    if (!frameActive) return false;
    if (!outline) {
        return draw_quad(x, y, width, height, 0.0f, 0.0f, 0.0f, 0.0f, color,
            BGFX_INVALID_HANDLE);
    }
    if (width <= 0.0f || height <= 0.0f) return true;
    return draw_quad(x, y, width, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, color,
        BGFX_INVALID_HANDLE)
        && draw_quad(x, y + height - 1.0f, width, 1.0f,
            0.0f, 0.0f, 0.0f, 0.0f, color, BGFX_INVALID_HANDLE)
        && draw_quad(x, y + 1.0f, 1.0f, std::max(0.0f, height - 2.0f),
            0.0f, 0.0f, 0.0f, 0.0f, color, BGFX_INVALID_HANDLE)
        && draw_quad(x + width - 1.0f, y + 1.0f,
            1.0f, std::max(0.0f, height - 2.0f),
            0.0f, 0.0f, 0.0f, 0.0f, color, BGFX_INVALID_HANDLE);
}

bool graphics_draw_circle(float x, float y, float radius,
    const GraphicsColor& color, bool outline) {
    if (!frameActive) return false;
    if (radius <= 0.0f) return true;
    constexpr uint16_t segments = 48;
    if (outline) {
        constexpr float thickness = 1.5f;
        for (uint16_t index = 0; index < segments; ++index) {
            const float angle = static_cast<float>(index) * 6.28318530718f / segments;
            const float nextAngle =
                static_cast<float>(index + 1) * 6.28318530718f / segments;
            const float x1 = x + std::cos(angle) * radius;
            const float y1 = y + std::sin(angle) * radius;
            const float x2 = x + std::cos(nextAngle) * radius;
            const float y2 = y + std::sin(nextAngle) * radius;
            const float length = std::hypot(x2 - x1, y2 - y1);
            if (!draw_quad((x1 + x2 - length) * 0.5f,
                (y1 + y2 - thickness) * 0.5f,
                length, thickness, 0.0f, 0.0f, 0.0f, 0.0f,
                color, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                std::atan2(y2 - y1, x2 - x1),
                length * 0.5f, thickness * 0.5f)) {
                return false;
            }
        }
        return true;
    }

    const uint16_t vertexCount = segments + 1;
    const uint16_t indexCount = segments * 3;
    if (bgfx::getAvailTransientVertexBuffer(vertexCount, vertexLayout) < vertexCount ||
        bgfx::getAvailTransientIndexBuffer(indexCount) < indexCount) {
        std::cerr << "[onyx.graphics] bgfx transient buffers exhausted\n";
        return false;
    }
    bgfx::TransientVertexBuffer vertexBuffer;
    bgfx::TransientIndexBuffer indexBuffer;
    bgfx::allocTransientVertexBuffer(&vertexBuffer, vertexCount, vertexLayout);
    bgfx::allocTransientIndexBuffer(&indexBuffer, indexCount);
    auto* vertices = reinterpret_cast<Vertex*>(vertexBuffer.data);
    auto* indices = reinterpret_cast<uint16_t*>(indexBuffer.data);
    const uint32_t packedColor = pack_color(color);
    float transformedX = 0.0f;
    float transformedY = 0.0f;
    graphics_transform_point(x, y, transformedX, transformedY);
    vertices[0] = { transformedX, transformedY, 0.0f, 0.0f, 0.0f, packedColor };
    for (uint16_t index = 0; index < segments; ++index) {
        const float angle = static_cast<float>(index) * 6.28318530718f / segments;
        graphics_transform_point(
            x + std::cos(angle) * radius,
            y + std::sin(angle) * radius,
            transformedX,
            transformedY);
        vertices[index + 1] = {
            transformedX,
            transformedY,
            0.0f, 0.0f, 0.0f, packedColor
        };
        indices[index * 3] = 0;
        indices[index * 3 + 1] = index + 1;
        indices[index * 3 + 2] = static_cast<uint16_t>((index + 1) % segments + 1);
    }
    bgfx::setVertexBuffer(0, &vertexBuffer);
    bgfx::setIndexBuffer(&indexBuffer);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_ALPHA);
    bgfx::submit(activeDrawView, colorProgram);
    return true;
}

bool graphics_draw_texture(bgfx::TextureHandle texture, float x, float y,
    float width, float height, bgfx::ProgramHandle program,
    float rotation, float originX, float originY) {
    if (!bgfx::isValid(texture) || !frameActive) return false;
    return draw_quad(x, y, width, height, 0.0f, 0.0f, 1.0f, 1.0f,
        currentDrawColor, texture, program, rotation, originX, originY);
}

void graphics_set_color(const GraphicsColor& color) {
    currentDrawColor = color;
}

void graphics_transform_translate(float x, float y) {
    currentTransform.x += currentTransform.a * x + currentTransform.c * y;
    currentTransform.y += currentTransform.b * x + currentTransform.d * y;
}

void graphics_transform_scale(float x, float y) {
    currentTransform.a *= x;
    currentTransform.b *= x;
    currentTransform.c *= y;
    currentTransform.d *= y;
}

void graphics_transform_rotate(float angle) {
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    const GraphicsTransform old = currentTransform;
    currentTransform.a = old.a * cosine + old.c * sine;
    currentTransform.b = old.b * cosine + old.d * sine;
    currentTransform.c = old.c * cosine - old.a * sine;
    currentTransform.d = old.d * cosine - old.b * sine;
}

void graphics_transform_push() {
    transformStack.push_back(currentTransform);
}

bool graphics_transform_pop() {
    if (transformStack.empty()) return false;
    currentTransform = transformStack.back();
    transformStack.pop_back();
    return true;
}

void graphics_transform_reset() {
    currentTransform = GraphicsTransform{};
    transformStack.clear();
}

void graphics_transform_point(float x, float y,
    float& outputX, float& outputY) {
    outputX = currentTransform.a * x + currentTransform.c * y + currentTransform.x;
    outputY = currentTransform.b * x + currentTransform.d * y + currentTransform.y;
}

bgfx::ProgramHandle graphics_load_shader_program(const std::string& name,
    std::string& error) {
    if (!bgfxInitialized) {
        error = "graphics module is not initialized";
        return BGFX_INVALID_HANDLE;
    }
    if (name.empty() || !std::all_of(name.begin(), name.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '_' || ch == '-';
        })) {
        error = "shader name may contain only letters, numbers, underscores, and hyphens";
        return BGFX_INVALID_HANDLE;
    }

    const std::string suffix = renderer_shader_suffix(bgfx::getRendererType());
    std::filesystem::path cacheDirectory;
    if (!compile_shader_pair(name, suffix, cacheDirectory, error)) {
        return BGFX_INVALID_HANDLE;
    }
    const std::filesystem::path vertexPath = cacheDirectory / ("vs_" + name + "_" + suffix + ".bin");
    const std::filesystem::path fragmentPath = cacheDirectory / ("fs_" + name + "_" + suffix + ".bin");
    bgfx::ProgramHandle program = load_program(vertexPath, fragmentPath);
    if (!bgfx::isValid(program)) {
        error = "could not load compiled shader pair '" + name + "' from " + cacheDirectory.string()
            + " for renderer " + bgfx::getRendererName(bgfx::getRendererType());
    }
    return program;
}

bool graphics_shader_is_initialized() {
    return bgfxInitialized;
}

void graphics_destroy_shader_program(bgfx::ProgramHandle program) {
    if (bgfxInitialized && bgfx::isValid(program)) bgfx::destroy(program);
}

bgfx::TextureHandle graphics_create_texture(SDL_Surface* surface, std::string& error) {
    if (!bgfxInitialized || !surface) {
        error = "graphics module is not initialized or the image surface is invalid";
        return BGFX_INVALID_HANDLE;
    }
    if (surface->w <= 0 || surface->h <= 0 ||
        surface->w > UINT16_MAX || surface->h > UINT16_MAX) {
        error = "image dimensions exceed bgfx texture limits";
        return BGFX_INVALID_HANDLE;
    }

    SDL_Surface* converted = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    if (!converted) {
        error = std::string("could not convert image pixels: ") + SDL_GetError();
        return BGFX_INVALID_HANDLE;
    }

    const size_t rowSize = static_cast<size_t>(converted->w) * 4;
    std::vector<uint8_t> pixels(rowSize * static_cast<size_t>(converted->h));
    if (SDL_MUSTLOCK(converted) && !SDL_LockSurface(converted)) {
        error = std::string("could not lock image pixels: ") + SDL_GetError();
        SDL_DestroySurface(converted);
        return BGFX_INVALID_HANDLE;
    }
    for (int row = 0; row < converted->h; ++row) {
        std::memcpy(pixels.data() + static_cast<size_t>(row) * rowSize,
            static_cast<const uint8_t*>(converted->pixels)
            + static_cast<size_t>(row) * converted->pitch,
            rowSize);
    }
    if (SDL_MUSTLOCK(converted)) SDL_UnlockSurface(converted);
    const uint16_t width = static_cast<uint16_t>(converted->w);
    const uint16_t height = static_cast<uint16_t>(converted->h);
    SDL_DestroySurface(converted);

    const bgfx::Memory* memory = bgfx::copy(
        pixels.data(), static_cast<uint32_t>(pixels.size()));
    bgfx::TextureHandle texture = bgfx::createTexture2D(
        width, height, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_NONE, memory);
    if (!bgfx::isValid(texture)) error = "bgfx could not create the image texture";
    return texture;
}

bool graphics_draw_debug_text(const std::string& text, float x, float y) {
    if (!debugFont || !frameActive) return false;
    SDL_Surface* outlineSurface = TTF_RenderText_Blended(
        debugFont, text.c_str(), text.size(), SDL_Color{ 0, 0, 0, 255 });
    if (!outlineSurface) {
        std::cerr << "[onyx.graphics] Could not render debug text outline: "
            << SDL_GetError() << "\n";
        return false;
    }

    SDL_Surface* surface = TTF_RenderText_Blended(
        debugFont, text.c_str(), text.size(), SDL_Color{ 255, 255, 255, 255 });
    if (!surface) {
        SDL_DestroySurface(outlineSurface);
        std::cerr << "[onyx.graphics] Could not render debug text: " << SDL_GetError() << "\n";
        return false;
    }

    std::string error;
    bgfx::TextureHandle outlineTexture = graphics_create_texture(outlineSurface, error);
    SDL_DestroySurface(outlineSurface);
    if (!bgfx::isValid(outlineTexture)) {
        SDL_DestroySurface(surface);
        std::cerr << "[onyx.graphics] " << error << "\n";
        return false;
    }

    bgfx::TextureHandle texture = graphics_create_texture(surface, error);
    const float width = static_cast<float>(surface->w);
    const float height = static_cast<float>(surface->h);
    SDL_DestroySurface(surface);
    if (!bgfx::isValid(texture)) {
        bgfx::destroy(outlineTexture);
        std::cerr << "[onyx.graphics] " << error << "\n";
        return false;
    }

    const GraphicsColor previousColor = currentDrawColor;
    graphics_set_color(GraphicsColor{});
    bool drawn = true;
    for (int offsetY = -1; offsetY <= 1; ++offsetY) {
        for (int offsetX = -1; offsetX <= 1; ++offsetX) {
            if (offsetX == 0 && offsetY == 0) continue;
            drawn = graphics_draw_texture(
                outlineTexture, x + offsetX, y + offsetY, width, height) && drawn;
        }
    }
    drawn = graphics_draw_texture(texture, x, y, width, height) && drawn;
    graphics_set_color(previousColor);
    bgfx::destroy(outlineTexture);
    bgfx::destroy(texture);
    return drawn;
}

std::string graphics_asset_path(const std::string& path) {
    const std::filesystem::path requested(path);
    if (requested.is_absolute() || assetRoot.empty()) return requested.string();
    return (assetRoot / requested).string();
}

int graphics_screen_width() {
    if (gGraphicsConfig.scaleMode == GraphicsScaleMode::Window
        && activeViewport.logicalWidth > 0) {
        return activeViewport.logicalWidth;
    }
    return gGraphicsConfig.width;
}

int graphics_screen_height() {
    if (gGraphicsConfig.scaleMode == GraphicsScaleMode::Window
        && activeViewport.logicalHeight > 0) {
        return activeViewport.logicalHeight;
    }
    return gGraphicsConfig.height;
}

float graphics_global_padding() {
    return globalPadding;
}

void graphics_set_global_padding(float padding) {
    globalPadding = padding;
}

void graphics_set_asset_root(const std::filesystem::path& root) {
    assetRoot = root;
}
