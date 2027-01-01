// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "script_bindings_internal.hpp"

#include "kaira/runtime/audio_engine.hpp"
#include "kaira/runtime/resource_manager.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace kaira::runtime::detail
{

namespace
{

AudioEngine *getAudioEngine(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    return (bridge && bridge->audio) ? *bridge->audio : nullptr;
}

} // namespace

std::string resolveLuaAssetPath(lua_State *L, const char *rawPath)
{
    if (!rawPath || rawPath[0] == '\0') {
        return {};
    }
    EngineBridge *bridge = getBridge(L);
    if (bridge && bridge->resources && *bridge->resources) {
        return (*bridge->resources)->resolveAssetPath(rawPath);
    }
    std::filesystem::path resolvedPath(rawPath);
    if (bridge && bridge->self && resolvedPath.is_relative() && !bridge->self->basePath().empty()) {
        resolvedPath = std::filesystem::path(bridge->self->basePath()) / resolvedPath;
    }
    return resolvedPath.lexically_normal().string();
}

bool playSourceFromResources(AudioEngine *audio,
                             ResourceManager *resources,
                             const std::string &resolvedOrRelativePath,
                             float volume,
                             float pitch,
                             bool loop,
                             std::string_view bus)
{
    if (!audio || !audio->isInitialized() || resolvedOrRelativePath.empty()) {
        return false;
    }
    if (resources && resources->isPacked()) {
        const AudioClipHandle handle = resources->loadAudioClip(resolvedOrRelativePath);
        if (const AudioClipResource *clip = resources->getAudioClip(handle)) {
            return audio->playSourceClip(*clip, volume, pitch, loop, bus);
        }
        return false;
    }
    const std::string path = resources ? resources->resolveAssetPath(resolvedOrRelativePath) : resolvedOrRelativePath;
    return audio->playSource(path, volume, pitch, loop, bus);
}

namespace
{

int luaAudioPlaySound(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const char *bus = luaL_optstring(L, 2, "Master");
    AudioEngine *audio = getAudioEngine(L);
    if (!audio) {
        lua_pushboolean(L, 0);
        return 1;
    }
    EngineBridge *bridge = getBridge(L);
    ResourceManager *resources = (bridge && bridge->resources) ? *bridge->resources : nullptr;
    if (resources && resources->isPacked()) {
        const AudioClipHandle handle = resources->loadAudioClip(path);
        const AudioClipResource *clip = resources->getAudioClip(handle);
        lua_pushboolean(L, (clip && audio->playSoundClip(*clip, bus)) ? 1 : 0);
        return 1;
    }
    lua_pushboolean(L, audio->playSound(resolveLuaAssetPath(L, path), bus) ? 1 : 0);
    return 1;
}

int luaAudioPlaySource(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const auto volume = static_cast<float>(luaL_optnumber(L, 2, 1.0));
    const auto pitch = static_cast<float>(luaL_optnumber(L, 3, 1.0));
    const bool loop = lua_toboolean(L, 4) != 0;
    const char *bus = luaL_optstring(L, 5, "Master");
    AudioEngine *audio = getAudioEngine(L);
    if (!audio) {
        lua_pushboolean(L, 0);
        return 1;
    }
    EngineBridge *bridge = getBridge(L);
    ResourceManager *resources = (bridge && bridge->resources) ? *bridge->resources : nullptr;
    if (resources && resources->isPacked()) {
        lua_pushboolean(L, playSourceFromResources(audio, resources, path, volume, pitch, loop, bus) ? 1 : 0);
        return 1;
    }
    lua_pushboolean(L, audio->playSource(resolveLuaAssetPath(L, path), volume, pitch, loop, bus) ? 1 : 0);
    return 1;
}

int luaAudioStopAllSources(lua_State *L)
{
    if (AudioEngine *audio = getAudioEngine(L)) {
        audio->stopAllSources();
    }
    return 0;
}

int luaAudioPlayMusic(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const bool loop = lua_isnoneornil(L, 2) ? true : (lua_toboolean(L, 2) != 0);
    const char *bus = luaL_optstring(L, 3, "Master");
    AudioEngine *audio = getAudioEngine(L);
    if (!audio) {
        lua_pushboolean(L, 0);
        return 1;
    }
    EngineBridge *bridge = getBridge(L);
    ResourceManager *resources = (bridge && bridge->resources) ? *bridge->resources : nullptr;
    if (resources && resources->isPacked()) {
        // read directly so music bytes are not duplicated in ResourceManager's clip cache
        std::vector<uint8_t> bytes;
        if (!resources->readAssetBytes(path, bytes)) {
            lua_pushboolean(L, 0);
            return 1;
        }
        lua_pushboolean(L, audio->playMusicFromMemory(std::move(bytes), loop, bus, path) ? 1 : 0);
        return 1;
    }
    lua_pushboolean(L, audio->playMusic(resolveLuaAssetPath(L, path), loop, bus) ? 1 : 0);
    return 1;
}

int luaAudioStopMusic(lua_State *L)
{
    if (AudioEngine *audio = getAudioEngine(L)) {
        audio->stopMusic();
    }
    return 0;
}

int luaAudioPauseMusic(lua_State *L)
{
    if (AudioEngine *audio = getAudioEngine(L)) {
        audio->pauseMusic();
    }
    return 0;
}

int luaAudioResumeMusic(lua_State *L)
{
    if (AudioEngine *audio = getAudioEngine(L)) {
        audio->resumeMusic();
    }
    return 0;
}

int luaAudioIsMusicPlaying(lua_State *L)
{
    AudioEngine *audio = getAudioEngine(L);
    lua_pushboolean(L, (audio && audio->isMusicPlaying()) ? 1 : 0);
    return 1;
}

int luaAudioAddBus(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const char *sendBus = luaL_optstring(L, 2, "Master");
    AudioEngine *audio = getAudioEngine(L);
    lua_pushboolean(L, (audio && audio->addBus(name, sendBus)) ? 1 : 0);
    return 1;
}

int luaAudioRemoveBus(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    AudioEngine *audio = getAudioEngine(L);
    lua_pushboolean(L, (audio && audio->removeBus(name)) ? 1 : 0);
    return 1;
}

int luaAudioHasBus(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    AudioEngine *audio = getAudioEngine(L);
    lua_pushboolean(L, (audio && audio->hasBus(name)) ? 1 : 0);
    return 1;
}

int luaAudioGetBusNames(lua_State *L)
{
    lua_newtable(L);
    AudioEngine *audio = getAudioEngine(L);
    if (!audio) {
        return 1;
    }
    const std::vector<std::string> names = audio->busNames();
    for (std::size_t i = 0; i < names.size(); ++i) {
        lua_pushlstring(L, names[i].data(), names[i].size());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

int luaAudioSetBusSend(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const char *sendBus = luaL_checkstring(L, 2);
    AudioEngine *audio = getAudioEngine(L);
    lua_pushboolean(L, (audio && audio->setBusSend(name, sendBus)) ? 1 : 0);
    return 1;
}

int luaAudioGetBusSend(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    AudioEngine *audio = getAudioEngine(L);
    const std::string sendBus = audio ? audio->busSend(name) : std::string{};
    lua_pushlstring(L, sendBus.data(), sendBus.size());
    return 1;
}

int luaAudioSetBusVolumeDb(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const auto db = static_cast<float>(luaL_checknumber(L, 2));
    if (AudioEngine *audio = getAudioEngine(L)) {
        audio->setBusVolumeDb(name, db);
    }
    return 0;
}

int luaAudioGetBusVolumeDb(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    AudioEngine *audio = getAudioEngine(L);
    lua_pushnumber(L, audio ? static_cast<lua_Number>(audio->busVolumeDb(name)) : 0.0);
    return 1;
}

int luaAudioSetBusMuted(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const bool muted = lua_toboolean(L, 2) != 0;
    if (AudioEngine *audio = getAudioEngine(L)) {
        audio->setBusMuted(name, muted);
    }
    return 0;
}

int luaAudioIsBusMuted(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    AudioEngine *audio = getAudioEngine(L);
    lua_pushboolean(L, (audio && audio->isBusMuted(name)) ? 1 : 0);
    return 1;
}

int luaAudioSetBusSolo(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const bool solo = lua_toboolean(L, 2) != 0;
    if (AudioEngine *audio = getAudioEngine(L)) {
        audio->setBusSolo(name, solo);
    }
    return 0;
}

int luaAudioIsBusSolo(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    AudioEngine *audio = getAudioEngine(L);
    lua_pushboolean(L, (audio && audio->isBusSolo(name)) ? 1 : 0);
    return 1;
}

int luaAudioDbToLinear(lua_State *L)
{
    const auto db = static_cast<float>(luaL_checknumber(L, 1));
    lua_pushnumber(L, static_cast<lua_Number>(AudioEngine::dbToLinear(db)));
    return 1;
}

int luaAudioLinearToDb(lua_State *L)
{
    const auto linear = static_cast<float>(luaL_checknumber(L, 1));
    lua_pushnumber(L, static_cast<lua_Number>(AudioEngine::linearToDb(linear)));
    return 1;
}

} // namespace

const luaL_Reg kAudioFunctions[] = {
    {"playSound", luaAudioPlaySound},
    {"playSource", luaAudioPlaySource},
    {"stopAllSources", luaAudioStopAllSources},
    {"playMusic", luaAudioPlayMusic},
    {"stopMusic", luaAudioStopMusic},
    {"pauseMusic", luaAudioPauseMusic},
    {"resumeMusic", luaAudioResumeMusic},
    {"isMusicPlaying", luaAudioIsMusicPlaying},
    {"addBus", luaAudioAddBus},
    {"removeBus", luaAudioRemoveBus},
    {"hasBus", luaAudioHasBus},
    {"getBusNames", luaAudioGetBusNames},
    {"setBusSend", luaAudioSetBusSend},
    {"getBusSend", luaAudioGetBusSend},
    {"setBusVolumeDb", luaAudioSetBusVolumeDb},
    {"getBusVolumeDb", luaAudioGetBusVolumeDb},
    {"setBusMuted", luaAudioSetBusMuted},
    {"isBusMuted", luaAudioIsBusMuted},
    {"setBusSolo", luaAudioSetBusSolo},
    {"isBusSolo", luaAudioIsBusSolo},
    {"dbToLinear", luaAudioDbToLinear},
    {"linearToDb", luaAudioLinearToDb},
    {nullptr, nullptr},
};

} // namespace kaira::runtime::detail
