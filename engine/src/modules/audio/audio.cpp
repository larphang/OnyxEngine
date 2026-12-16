#include "audio.hpp"

#include <new>
#include <string>
#include <unordered_set>

#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>
extern "C"
{
#include <lauxlib.h>
}

#include "modules/graphics/graphics.hpp"

namespace {

constexpr const char* soundMetatable = "Onyx.Sound";
constexpr const char* audioMetatable = "Onyx.Audio";
constexpr const char* sourceMetatable = "Onyx.AudioSource";

struct Sound
{
    MIX_Track* track = nullptr;
    MIX_Audio* ownedAudio = nullptr;
};

struct Audio
{
    MIX_Audio* handle = nullptr;
};

struct AudioSource
{
    std::string path;
    MIX_Audio* audio = nullptr;
    MIX_Track* track = nullptr;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool looping = false;
    bool predecode = true;
};

MIX_Mixer* mixer = nullptr;
int mixerFrequency = 0;
std::unordered_set<Sound*> sounds;
std::unordered_set<MIX_Audio*> audioHandles;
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

MIX_Audio* load_audio(const std::string& path, bool predecode) {
    MIX_Audio* audio = MIX_LoadAudio(mixer, path.c_str(), predecode);
    if (audio)
        audioHandles.insert(audio);
    return audio;
}

void destroy_audio(MIX_Audio*& audio) {
    if (!audio)
        return;
    audioHandles.erase(audio);
    MIX_DestroyAudio(audio);
    audio = nullptr;
}

void destroy_sound(Sound* sound) {
    if (sound->track) {
        MIX_StopTrack(sound->track, 0);
        MIX_DestroyTrack(sound->track);
        sound->track = nullptr;
    }
    destroy_audio(sound->ownedAudio);
}

void stop_source_track(AudioSource* source) {
    if (source->track)
        MIX_StopTrack(source->track, 0);
}

int l_audio_gc(lua_State* L) {
    Audio* audio = check_audio(L, 1);
    destroy_audio(audio->handle);
    loadedAudioObjects.erase(audio);
    return 0;
}

int l_sound_gc(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    destroy_sound(sound);
    sounds.erase(sound);
    return 0;
}

int l_sound_stop(lua_State* L) {
    destroy_sound(check_sound(L, 1));
    return 0;
}

int l_sound_pause(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    if (sound->track && !MIX_PauseTrack(sound->track)) {
        return luaL_error(L, "could not pause audio: %s", SDL_GetError());
    }
    return 0;
}

int l_sound_resume(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    if (sound->track && !MIX_ResumeTrack(sound->track)) {
        return luaL_error(L, "could not resume audio: %s", SDL_GetError());
    }
    return 0;
}

int l_sound_set_volume(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    const float volume = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, volume >= 0.0f && volume <= 1.0f, 2,
        "volume must be between zero and one");
    if (sound->track && !MIX_SetTrackGain(sound->track, volume)) {
        return luaL_error(L, "could not set audio volume: %s", SDL_GetError());
    }
    return 0;
}

int l_sound_set_pitch(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    const float pitch = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, pitch > 0.0f, 2, "pitch must be greater than zero");
    if (sound->track && !MIX_SetTrackFrequencyRatio(sound->track, pitch)) {
        return luaL_error(L, "could not set audio pitch: %s", SDL_GetError());
    }
    return 0;
}

int l_sound_is_playing(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    lua_pushboolean(L, sound->track && MIX_TrackPlaying(sound->track));
    return 1;
}

int l_sound_tell(lua_State* L) {
    Sound* sound = check_sound(L, 1);
    const Sint64 position = sound->track
        ? MIX_GetTrackPlaybackPosition(sound->track)
        : 0;
    lua_pushnumber(L, position > 0 && mixerFrequency > 0
        ? static_cast<lua_Number>(position) / mixerFrequency
        : 0.0);
    return 1;
}

int l_audio_load(lua_State* L) {
    const char* rawPath = luaL_checkstring(L, 1);
    const char* mode = luaL_optstring(L, 2, "static");
    const std::string path = graphics_asset_path(rawPath);
    MIX_Audio* handle = load_audio(path, std::string(mode) != "stream");
    if (!handle) {
        return luaL_error(L, "could not load audio '%s': %s", path.c_str(), SDL_GetError());
    }
    auto* audio = static_cast<Audio*>(lua_newuserdata(L, sizeof(Audio)));
    audio->handle = handle;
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

    MIX_Audio* audio = nullptr;
    bool ownsAudio = false;
    std::string path;
    if (usesLoadedAudio) {
        audio = check_audio(L, 1)->handle;
        if (!audio)
            return luaL_error(L, "audio source has been destroyed");
    }
    else {
        const char* rawPath = luaL_checkstring(L, 1);
        const char* mode = luaL_optstring(L, 2, "static");
        path = graphics_asset_path(rawPath);
        audio = load_audio(path, std::string(mode) != "stream");
        if (!audio) {
            return luaL_error(L, "could not load audio '%s': %s", path.c_str(), SDL_GetError());
        }
        ownsAudio = true;
    }

    MIX_Track* track = MIX_CreateTrack(mixer);
    if (!track) {
        if (ownsAudio)
            destroy_audio(audio);
        return luaL_error(L, "could not create audio track: %s", SDL_GetError());
    }
    if (!MIX_SetTrackAudio(track, audio)) {
        MIX_DestroyTrack(track);
        if (ownsAudio)
            destroy_audio(audio);
        return luaL_error(L, "could not assign audio to track: %s", SDL_GetError());
    }
    if (!MIX_SetTrackGain(track, volume) || !MIX_SetTrackFrequencyRatio(track, pitch)) {
        MIX_DestroyTrack(track);
        if (ownsAudio)
            destroy_audio(audio);
        return luaL_error(L, "could not configure audio track: %s", SDL_GetError());
    }

    const SDL_PropertiesID options = SDL_CreateProperties();
    if (!options) {
        MIX_DestroyTrack(track);
        if (ownsAudio)
            destroy_audio(audio);
        return luaL_error(L, "could not create audio playback options: %s", SDL_GetError());
    }
    const bool loopsSet = SDL_SetNumberProperty(
        options, MIX_PROP_PLAY_LOOPS_NUMBER, looping ? -1 : 0);
    const bool played = loopsSet && MIX_PlayTrack(track, options);
    SDL_DestroyProperties(options);
    if (!played) {
        MIX_DestroyTrack(track);
        if (ownsAudio)
            destroy_audio(audio);
        return luaL_error(L, path.empty() ? "could not start audio: %s" : "could not start audio '%s': %s",
            path.empty() ? SDL_GetError() : path.c_str(),
            path.empty() ? "" : SDL_GetError());
    }

    auto* sound = static_cast<Sound*>(lua_newuserdata(L, sizeof(Sound)));
    sound->track = track;
    sound->ownedAudio = ownsAudio ? audio : nullptr;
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

int l_source_gc(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    if (source->track) {
        MIX_StopTrack(source->track, 0);
        MIX_DestroyTrack(source->track);
        source->track = nullptr;
    }
    destroy_audio(source->audio);
    audioSources.erase(source);
    source->~AudioSource();
    return 0;
}

int l_source_play(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    if (!source->audio)
        return luaL_error(L, "audio source has been destroyed");
    if (!source->track) {
        source->track = MIX_CreateTrack(mixer);
        if (!source->track) {
            return luaL_error(L, "could not create audio track: %s", SDL_GetError());
        }
        if (!MIX_SetTrackAudio(source->track, source->audio)) {
            MIX_DestroyTrack(source->track);
            source->track = nullptr;
            return luaL_error(L, "could not assign audio to track: %s", SDL_GetError());
        }
    }
    if (!MIX_SetTrackGain(source->track, source->volume) || !MIX_SetTrackFrequencyRatio(source->track, source->pitch)) {
        return luaL_error(L, "could not configure audio track: %s", SDL_GetError());
    }

    const SDL_PropertiesID options = SDL_CreateProperties();
    if (!options)
        return luaL_error(L, "could not create playback options: %s", SDL_GetError());
    const bool loopsSet = SDL_SetNumberProperty(
        options, MIX_PROP_PLAY_LOOPS_NUMBER, source->looping ? -1 : 0);
    const bool played = loopsSet && MIX_PlayTrack(source->track, options);
    SDL_DestroyProperties(options);
    if (!played)
        return luaL_error(L, "could not start audio: %s", SDL_GetError());
    return 0;
}

int l_source_stop(lua_State* L) {
    stop_source_track(check_source(L, 1));
    return 0;
}

int l_source_pause(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    if (source->track && !MIX_PauseTrack(source->track)) {
        return luaL_error(L, "could not pause audio: %s", SDL_GetError());
    }
    return 0;
}

int l_source_resume(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    if (source->track && !MIX_ResumeTrack(source->track)) {
        return luaL_error(L, "could not resume audio: %s", SDL_GetError());
    }
    return 0;
}

int l_source_set_looping(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    source->looping = lua_toboolean(L, 2) != 0;
    if (source->track && !MIX_SetTrackLoops(source->track, source->looping ? -1 : 0)) {
        return luaL_error(L, "could not change audio looping: %s", SDL_GetError());
    }
    return 0;
}

int l_source_set_volume(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    source->volume = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, source->volume >= 0.0f && source->volume <= 1.0f,
        2, "volume must be between zero and one");
    if (source->track && !MIX_SetTrackGain(source->track, source->volume)) {
        return luaL_error(L, "could not set audio volume: %s", SDL_GetError());
    }
    return 0;
}

int l_source_set_pitch(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    source->pitch = static_cast<float>(luaL_checknumber(L, 2));
    luaL_argcheck(L, source->pitch > 0.0f, 2, "pitch must be greater than zero");
    if (source->track && !MIX_SetTrackFrequencyRatio(source->track, source->pitch)) {
        return luaL_error(L, "could not set audio pitch: %s", SDL_GetError());
    }
    return 0;
}

int l_source_is_playing(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    lua_pushboolean(L, source->track && MIX_TrackPlaying(source->track));
    return 1;
}

int l_source_tell(lua_State* L) {
    AudioSource* source = check_source(L, 1);
    const Sint64 position = source->track
        ? MIX_GetTrackPlaybackPosition(source->track)
        : 0;
    const char* unit = luaL_optstring(L, 2, "seconds");
    if (std::string(unit) == "samples") {
        lua_pushinteger(L, position > 0 ? position : 0);
    }
    else {
        luaL_argcheck(L, std::string(unit) == "seconds", 2,
            "unit must be 'seconds' or 'samples'");
        lua_pushnumber(L, position > 0 && mixerFrequency > 0
            ? static_cast<lua_Number>(position) / mixerFrequency
            : 0.0);
    }
    return 1;
}

int l_source_clone(lua_State* L) {
    AudioSource* original = check_source(L, 1);
    MIX_Audio* audio = load_audio(original->path, original->predecode);
    if (!audio) {
        return luaL_error(L, "could not clone audio '%s': %s",
            original->path.c_str(), SDL_GetError());
    }
    auto* clone = new (lua_newuserdata(L, sizeof(AudioSource))) AudioSource();
    clone->path = original->path;
    clone->audio = audio;
    clone->volume = original->volume;
    clone->pitch = original->pitch;
    clone->looping = original->looping;
    clone->predecode = original->predecode;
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
    MIX_Audio* audio = load_audio(path, predecode);
    if (!audio) {
        return luaL_error(L, "could not load audio '%s': %s", path.c_str(), SDL_GetError());
    }
    auto* source = new (lua_newuserdata(L, sizeof(AudioSource))) AudioSource();
    source->path = path;
    source->audio = audio;
    source->predecode = predecode;
    luaL_getmetatable(L, sourceMetatable);
    lua_setmetatable(L, -2);
    audioSources.insert(source);
    return 1;
}

int l_stop_sources(lua_State*) {
    for (AudioSource* source : audioSources)
        stop_source_track(source);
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
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        lua_pushfstring(L, "could not initialize audio: %s", SDL_GetError());
        return false;
    }
    if (!MIX_Init()) {
        lua_pushfstring(L, "could not initialize SDL_mixer: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }

    mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (!mixer) {
        lua_pushfstring(L, "could not create audio mixer: %s", SDL_GetError());
        MIX_Quit();
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    SDL_AudioSpec mixerFormat;
    if (!MIX_GetMixerFormat(mixer, &mixerFormat)) {
        lua_pushfstring(L, "could not query audio mixer format: %s", SDL_GetError());
        MIX_DestroyMixer(mixer);
        mixer = nullptr;
        MIX_Quit();
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    mixerFrequency = mixerFormat.freq;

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
    for (AudioSource* source : audioSources) {
        if (source->track) {
            MIX_StopTrack(source->track, 0);
            MIX_DestroyTrack(source->track);
            source->track = nullptr;
        }
        source->audio = nullptr;
    }
    audioSources.clear();
    for (MIX_Audio* audio : audioHandles)
        MIX_DestroyAudio(audio);
    audioHandles.clear();
    for (Audio* audio : loadedAudioObjects)
        audio->handle = nullptr;
    loadedAudioObjects.clear();
    if (mixer) {
        MIX_DestroyMixer(mixer);
        mixer = nullptr;
    }
    MIX_Quit();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    mixerFrequency = 0;
}
