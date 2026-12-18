#include "audio.hpp"

#include <new>
#include <string>
#include <unordered_set>

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "lua_compat.hpp"
#include "modules/graphics/graphics.hpp"

namespace {

constexpr const char* soundMetatable = "Onyx.Sound";
constexpr const char* audioMetatable = "Onyx.Audio";
constexpr const char* sourceMetatable = "Onyx.AudioSource";

struct Sound
{
    ma_sound handle{};
    ma_uint64 pausedCursor = 0;
    bool initialized = false;
    bool paused = false;
};

struct Audio
{
    ma_sound handle{};
    std::string path;
    bool predecode = true;
    bool initialized = false;
};

struct AudioSource
{
    ma_sound handle{};
    std::string path;
    ma_uint64 pausedCursor = 0;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool looping = false;
    bool predecode = true;
    bool initialized = false;
    bool paused = false;
};

ma_engine audioEngine{};
bool audioEngineInitialized = false;
std::unordered_set<Sound*> sounds;
std::unordered_set<Audio*> loadedAudioObjects;
std::unordered_set<AudioSource*> audioSources;

Sound* check_sound(lua_State* L, int index) {
    return static_cast<Sound*>(luaL_checkudata(L, index, soundMetatable));
}

Audio* check_audio(lua_State* L, int index) {
    return static_cast<Audio*>(luaL_checkudata(L, index, audioMetatable));
}

AudioSource* check_source(lua_State* L, int index) {
    return static_cast<AudioSource*>(luaL_checkudata(L, index, sourceMetatable));
}

ma_result init_sound_from_file(ma_sound* sound, const std::string& path, bool predecode) {
    const ma_uint32 flags = predecode ? MA_SOUND_FLAG_DECODE : MA_SOUND_FLAG_STREAM;
    return ma_sound_init_from_file(
        &audioEngine, path.c_str(), flags, nullptr, nullptr, sound);
}

void destroy_sound(Sound* sound) {
    if (!sound->initialized)
        return;
    ma_sound_stop(&sound->handle);
    ma_sound_uninit(&sound->handle);
    sound->initialized = false;
    sound->paused = false;
    sound->pausedCursor = 0;
}

void destroy_source_sound(AudioSource* source) {
    if (!source->initialized)
        return;
    ma_sound_stop(&source->handle);
    ma_sound_uninit(&source->handle);
    source->initialized = false;
    source->paused = false;
    source->pausedCursor = 0;
}

ma_result pause_sound(ma_sound* sound, bool initialized, bool& paused, ma_uint64& cursor) {
    if (!initialized || paused || !ma_sound_is_playing(sound))
        return MA_SUCCESS;
    ma_result result = ma_sound_get_cursor_in_pcm_frames(sound, &cursor);
    if (result != MA_SUCCESS)
        return result;
    result = ma_sound_stop(sound);
    if (result == MA_SUCCESS)
        paused = true;
    return result;
}

ma_result resume_sound(ma_sound* sound, bool initialized, bool& paused, ma_uint64 cursor) {
    if (!initialized || !paused)
        return MA_SUCCESS;
    ma_result result = ma_sound_seek_to_pcm_frame(sound, cursor);
    if (result != MA_SUCCESS)
        return result;
    result = ma_sound_start(sound);
    if (result == MA_SUCCESS)
        paused = false;
    return result;
}

ma_result stop_source(AudioSource* source) {
    if (!source->initialized)
        return MA_SUCCESS;
    ma_result result = ma_sound_stop(&source->handle);
    if (result != MA_SUCCESS)
        return result;
    result = ma_sound_seek_to_pcm_frame(&source->handle, 0);
    if (result == MA_SUCCESS) {
        source->paused = false;
        source->pausedCursor = 0;
    }
    return result;
}

void set_source_properties(AudioSource* source) {
    ma_sound_set_looping(&source->handle, source->looping);
    ma_sound_set_volume(&source->handle, source->volume);
    ma_sound_set_pitch(&source->handle, source->pitch);
}

ma_result get_cursor(
    const ma_sound* sound,
    bool initialized,
    bool paused,
    ma_uint64 pausedCursor,
    ma_uint64* cursor)
{
    *cursor = 0;
    if (!initialized)
        return MA_SUCCESS;
    if (paused) {
        *cursor = pausedCursor;
        return MA_SUCCESS;
    }
    return ma_sound_get_cursor_in_pcm_frames(sound, cursor);
}

int l_audio_gc(lua_State* L) {
    Audio* audio = check_audio(L, 1);
    if (audio->initialized) {
        ma_sound_uninit(&audio->handle);
        audio->initialized = false;
    }
    loadedAudioObjects.erase(audio);
    audio->~Audio();
    return 0;
}

int l_sound_gc(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    destroy_sound(sound);
    sounds.erase(sound);
    sound->~Sound();
    return 0;
}

int l_source_gc(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    destroy_source_sound(source);
    audioSources.erase(source);
    source->~AudioSource();
    return 0;
}

int l_sound_stop(lua_State* L) {
    destroy_sound(check_sound(L, 1));
    return 0;
}

int l_sound_pause(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    const ma_result result = pause_sound(
        &sound->handle, sound->initialized, sound->paused, sound->pausedCursor);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not pause audio: %s", ma_result_description(result));
    return 0;
}

int l_sound_resume(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    const ma_result result = resume_sound(
        &sound->handle, sound->initialized, sound->paused, sound->pausedCursor);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not resume audio: %s", ma_result_description(result));
    return 0;
}

int l_sound_set_volume(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    const float volume = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, volume >= 0.0f && volume <= 1.0f, 2,
        "volume must be between zero and one");
    if (sound->initialized)
        ma_sound_set_volume(&sound->handle, volume);
    return 0;
}

int l_sound_set_pitch(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    const float pitch = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, pitch > 0.0f, 2, "pitch must be greater than zero");
    if (sound->initialized)
        ma_sound_set_pitch(&sound->handle, pitch);
    return 0;
}

int l_sound_is_playing(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    lua_pushboolean(L,
        sound->initialized && !sound->paused && ma_sound_is_playing(&sound->handle));
    return 1;
}

int l_sound_tell(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    ma_uint64 cursor = 0;
    ma_result result = get_cursor(
        &sound->handle, sound->initialized, sound->paused, sound->pausedCursor, &cursor);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not query audio position: %s", ma_result_description(result));
    if (!sound->initialized) {
        lua_pushnumber(L, 0.0);
        return 1;
    }

    ma_uint32 sampleRate = 0;
    result = ma_sound_get_data_format(
        &sound->handle, nullptr, nullptr, &sampleRate, nullptr, 0);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not query audio format: %s", ma_result_description(result));
    lua_pushnumber(L, sampleRate > 0
        ? static_cast<lua_Number>(cursor) / sampleRate
        : 0.0);
    return 1;
}

int l_audio_load(lua_State* L) {
    const char* rawPath = luaL_checkstring(L, 1);
    const char* mode = luaL_optstring(L, 2, "static");
    const std::string path = graphics_asset_path(rawPath);
    const bool predecode = std::string(mode) != "stream";

    auto* audio = new (lua_newuserdata(L, sizeof(Audio))) Audio();
    audio->path = path;
    audio->predecode = predecode;
    const ma_result result = init_sound_from_file(&audio->handle, path, predecode);
    if (result != MA_SUCCESS) {
        audio->~Audio();
        lua_pop(L, 1);
        return luaL_error(L, "could not load audio '%s': %s",
            path.c_str(), ma_result_description(result));
    }
    audio->initialized = true;

    luaL_getmetatable(L, audioMetatable);
    lua_setmetatable(L, -2);
    loadedAudioObjects.insert(audio);
    return 1;
}

int l_audio_play(lua_State* L) {
    const bool usesLoadedAudio = luaL_testudata(L, 1, audioMetatable) != nullptr;
    const int optionsIndex = usesLoadedAudio ? 2 : 3;
    const bool looping = lua_toboolean(L, optionsIndex) != 0;
    const float volume = static_cast<float>(luaL_optnumber(L, optionsIndex + 1, 1.0));
    const float pitch = static_cast<float>(luaL_optnumber(L, optionsIndex + 2, 1.0));
    luaL_argcheck(L, volume >= 0.0f && volume <= 1.0f, optionsIndex + 1,
        "volume must be between zero and one");
    luaL_argcheck(L, pitch > 0.0f, optionsIndex + 2, "pitch must be greater than zero");

    std::string path;
    Audio* audio = nullptr;
    bool predecode = true;
    if (usesLoadedAudio) {
        audio = check_audio(L, 1);
        if (!audio->initialized)
            return luaL_error(L, "audio source has been destroyed");
        path = audio->path;
        predecode = audio->predecode;
    }
    else {
        const char* rawPath = luaL_checkstring(L, 1);
        const char* mode = luaL_optstring(L, 2, "static");
        path = graphics_asset_path(rawPath);
        predecode = std::string(mode) != "stream";
    }

    auto* sound = new (lua_newuserdata(L, sizeof(Sound))) Sound();
    ma_result result;
    if (audio && predecode) {
        result = ma_sound_init_copy(
            &audioEngine, &audio->handle, 0, nullptr, &sound->handle);
    }
    else {
        result = init_sound_from_file(&sound->handle, path, predecode);
    }
    if (result != MA_SUCCESS) {
        sound->~Sound();
        lua_pop(L, 1);
        return luaL_error(L, "could not load audio '%s': %s",
            path.c_str(), ma_result_description(result));
    }
    sound->initialized = true;

    ma_sound_set_looping(&sound->handle, looping);
    ma_sound_set_volume(&sound->handle, volume);
    ma_sound_set_pitch(&sound->handle, pitch);
    result = ma_sound_start(&sound->handle);
    if (result != MA_SUCCESS) {
        destroy_sound(sound);
        sound->~Sound();
        lua_pop(L, 1);
        return luaL_error(L, "could not start audio '%s': %s",
            path.c_str(), ma_result_description(result));
    }

    luaL_getmetatable(L, soundMetatable);
    lua_setmetatable(L, -2);
    sounds.insert(sound);
    return 1;
}

int l_audio_stop_all(lua_State*) {
    for (Sound* sound : sounds)
        destroy_sound(sound);
    return 0;
}

int l_source_play(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    if (!source->initialized) {
        const ma_result result = init_sound_from_file(
            &source->handle, source->path, source->predecode);
        if (result != MA_SUCCESS) {
            return luaL_error(L, "could not load audio '%s': %s",
                source->path.c_str(), ma_result_description(result));
        }
        source->initialized = true;
    }
    else {
        const ma_result result = stop_source(source);
        if (result != MA_SUCCESS)
            return luaL_error(L, "could not reset audio: %s", ma_result_description(result));
    }

    set_source_properties(source);
    const ma_result result = ma_sound_start(&source->handle);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not start audio: %s", ma_result_description(result));
    return 0;
}

int l_source_stop(lua_State* L) {
    const ma_result result = stop_source(check_source(L, 1));
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not stop audio: %s", ma_result_description(result));
    return 0;
}

int l_source_pause(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    const ma_result result = pause_sound(
        &source->handle, source->initialized, source->paused, source->pausedCursor);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not pause audio: %s", ma_result_description(result));
    return 0;
}

int l_source_resume(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    const ma_result result = resume_sound(
        &source->handle, source->initialized, source->paused, source->pausedCursor);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not resume audio: %s", ma_result_description(result));
    return 0;
}

int l_source_set_looping(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    source->looping = lua_toboolean(L, 2) != 0;
    if (source->initialized)
        ma_sound_set_looping(&source->handle, source->looping);
    return 0;
}

int l_source_set_volume(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    source->volume = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, source->volume >= 0.0f && source->volume <= 1.0f,
        2, "volume must be between zero and one");
    if (source->initialized)
        ma_sound_set_volume(&source->handle, source->volume);
    return 0;
}

int l_source_set_pitch(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    source->pitch = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, source->pitch > 0.0f, 2, "pitch must be greater than zero");
    if (source->initialized)
        ma_sound_set_pitch(&source->handle, source->pitch);
    return 0;
}

int l_source_is_playing(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    lua_pushboolean(L,
        source->initialized && !source->paused && ma_sound_is_playing(&source->handle));
    return 1;
}

int l_source_tell(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    const char* unit = luaL_optstring(L, 2, "seconds");
    const bool samples = std::string(unit) == "samples";
    luaL_argcheck(L, samples || std::string(unit) == "seconds", 2,
        "unit must be 'seconds' or 'samples'");

    ma_uint64 cursor = 0;
    ma_result result = get_cursor(
        &source->handle, source->initialized, source->paused, source->pausedCursor, &cursor);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not query audio position: %s", ma_result_description(result));
    if (samples) {
        lua_pushinteger(L, static_cast<lua_Integer>(cursor));
        return 1;
    }
    if (!source->initialized) {
        lua_pushnumber(L, 0.0);
        return 1;
    }

    ma_uint32 sampleRate = 0;
    result = ma_sound_get_data_format(
        &source->handle, nullptr, nullptr, &sampleRate, nullptr, 0);
    if (result != MA_SUCCESS)
        return luaL_error(L, "could not query audio format: %s", ma_result_description(result));
    lua_pushnumber(L, sampleRate > 0
        ? static_cast<lua_Number>(cursor) / sampleRate
        : 0.0);
    return 1;
}

int l_source_clone(lua_State* L) {
    AudioSource* original = check_source(L, 1);
    auto* clone = new (lua_newuserdata(L, sizeof(AudioSource))) AudioSource();
    clone->path = original->path;
    clone->volume = original->volume;
    clone->pitch = original->pitch;
    clone->looping = original->looping;
    clone->predecode = original->predecode;

    const ma_result result = init_sound_from_file(
        &clone->handle, clone->path, clone->predecode);
    if (result != MA_SUCCESS) {
        clone->~AudioSource();
        lua_pop(L, 1);
        return luaL_error(L, "could not clone audio '%s': %s",
            original->path.c_str(), ma_result_description(result));
    }
    clone->initialized = true;
    set_source_properties(clone);

    luaL_getmetatable(L, sourceMetatable);
    lua_setmetatable(L, -2);
    audioSources.insert(clone);
    return 1;
}

int l_new_source(lua_State* L) {
    const char* rawPath = luaL_checkstring(L, 1);
    const char* mode = luaL_optstring(L, 2, "static");
    const bool predecode = std::string(mode) == "static";
    luaL_argcheck(L, predecode || std::string(mode) == "stream", 2,
        "source mode must be 'static' or 'stream'");
    const std::string path = graphics_asset_path(rawPath);

    auto* source = new (lua_newuserdata(L, sizeof(AudioSource))) AudioSource();
    source->path = path;
    source->predecode = predecode;
    const ma_result result = init_sound_from_file(
        &source->handle, path, source->predecode);
    if (result != MA_SUCCESS) {
        source->~AudioSource();
        lua_pop(L, 1);
        return luaL_error(L, "could not load audio '%s': %s",
            path.c_str(), ma_result_description(result));
    }
    source->initialized = true;

    luaL_getmetatable(L, sourceMetatable);
    lua_setmetatable(L, -2);
    audioSources.insert(source);
    return 1;
}

int l_stop_sources(lua_State*) {
    for (AudioSource* source : audioSources)
        stop_source(source);
    for (Sound* sound : sounds)
        destroy_sound(sound);
    return 0;
}

const luaL_Reg soundMethods[] = {
    { "stop", l_sound_stop },
    { "pause", l_sound_pause },
    { "resume", l_sound_resume },
    { "setVolume", l_sound_set_volume },
    { "setPitch", l_sound_set_pitch },
    { "isPlaying", l_sound_is_playing },
    { "tell", l_sound_tell },
    { nullptr, nullptr } };

const luaL_Reg sourceMethods[] = {
    { "play", l_source_play },
    { "stop", l_source_stop },
    { "pause", l_source_pause },
    { "resume", l_source_resume },
    { "setLooping", l_source_set_looping },
    { "setVolume", l_source_set_volume },
    { "setPitch", l_source_set_pitch },
    { "isPlaying", l_source_is_playing },
    { "tell", l_source_tell },
    { "clone", l_source_clone },
    { nullptr, nullptr } };

const luaL_Reg audioFunctions[] = {
    { "load", l_audio_load },
    { "play", l_audio_play },
    { "stopAll", l_audio_stop_all },
    { nullptr, nullptr } };

const luaL_Reg sourceFunctions[] = {
    { "newSource", l_new_source },
    { "stop", l_stop_sources },
    { nullptr, nullptr } };

} // namespace

bool register_audio(lua_State* L) {
    const ma_result result = ma_engine_init(nullptr, &audioEngine);
    if (result != MA_SUCCESS) {
        lua_pushfstring(L, "could not initialize audio: %s", ma_result_description(result));
        return false;
    }
    audioEngineInitialized = true;

    luaL_newmetatable(L, soundMetatable);
    lua_pushcfunction(L, l_sound_gc);
    lua_setfield(L, -2, "__gc");
    lua_newtable(L);
    luaL_setfuncs(L, soundMethods, 0);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    luaL_newmetatable(L, audioMetatable);
    lua_pushcfunction(L, l_audio_gc);
    lua_setfield(L, -2, "__gc");
    lua_pop(L, 1);

    luaL_newmetatable(L, sourceMetatable);
    lua_pushcfunction(L, l_source_gc);
    lua_setfield(L, -2, "__gc");
    lua_newtable(L);
    luaL_setfuncs(L, sourceMethods, 0);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    lua_getglobal(L, "onyx");
    lua_newtable(L);
    luaL_setfuncs(L, audioFunctions, 0);
    luaL_setfuncs(L, sourceFunctions, 0);
    lua_setfield(L, -2, "audio");
    lua_pop(L, 1);
    return true;
}

void shutdown_audio() {
    for (Sound* sound : sounds)
        destroy_sound(sound);
    sounds.clear();

    for (AudioSource* source : audioSources)
        destroy_source_sound(source);
    audioSources.clear();

    for (Audio* audio : loadedAudioObjects) {
        if (audio->initialized) {
            ma_sound_uninit(&audio->handle);
            audio->initialized = false;
        }
    }
    loadedAudioObjects.clear();

    if (audioEngineInitialized) {
        ma_engine_uninit(&audioEngine);
        audioEngineInitialized = false;
    }
}
