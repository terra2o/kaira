// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/tween.hpp"

#include <entt.hpp>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace kaira::runtime
{
class AudioEngine;
class Input;
class PhysicsWorld2D;
class ResourceManager;
class RuntimeScene;
class UiContext;
} // namespace kaira::runtime

namespace kaira::runtime::detail
{

inline constexpr const char *kEntityMetatable = "kaira.Entity";
inline constexpr const char *kTweenMetatable = "kaira.Tween";
inline constexpr const char *kEngineRegistryKey = "kaira.ScriptEngine";

struct EntityUserdata {
    RuntimeScene *scene = nullptr;
    entt::entity entity = entt::null;
};

struct EngineBridge {
    ScriptEngine *self = nullptr;
    RuntimeScene **scene = nullptr;
    const Input **input = nullptr;
    PhysicsWorld2D **physics = nullptr;
    SignalDispatcher **signals = nullptr;
    TweenManager **tweens = nullptr;
    UiContext **ui = nullptr;
    AudioEngine **audio = nullptr;
    ResourceManager **resources = nullptr;
    std::unordered_set<std::uint64_t> *luaConnections = nullptr;
    std::unordered_set<int> *luaTweenRefs = nullptr;
    std::unordered_map<std::uint64_t, int> *luaUiEventRefs = nullptr;
    ScriptEngine::LogCallback *log = nullptr;
    ScriptEngine::CameraProvider *cameraProvider = nullptr;
};

struct TweenUserdata {
    TweenId id = kInvalidTweenId;
};

// shared helpers defined in script_engine.cpp
EngineBridge *getBridge(lua_State *L);
EntityUserdata *checkEntity(lua_State *L, int index);
void pushEntity(lua_State *L, RuntimeScene *scene, entt::entity entity);
bool readVecFromTable(lua_State *L, int index, int count, float *outValues);
std::string resolveLuaAssetPath(lua_State *L, const char *rawPath);
bool playSourceFromResources(AudioEngine *audio,
                             ResourceManager *resources,
                             const std::string &resolvedOrRelativePath,
                             float volume,
                             float pitch,
                             bool loop,
                             std::string_view bus = "Master");
void pushSignalArg(lua_State *L, RuntimeScene *scene, const SignalArg &arg);

// entity methods defined in script_engine.cpp / script_bindings_components.cpp
int entityDestroy(lua_State *L);
int entityIsValid(lua_State *L);
int entityGetParent(lua_State *L);
int entitySetParent(lua_State *L);
int entityGetChildren(lua_State *L);
int entityFindChild(lua_State *L);
int entityFindByPath(lua_State *L);
int entityIsDescendantOf(lua_State *L);
int entityIsEnabled(lua_State *L);
int entitySetEnabled(lua_State *L);
int entityIsVisibleInHierarchy(lua_State *L);
int entityIsEnabledInHierarchy(lua_State *L);
int entityConnectSignal(lua_State *L);
int entityDisconnectSignal(lua_State *L);
int entityEmitSignal(lua_State *L);
int sceneCreateEntity(lua_State *L);
int entityAddComponent(lua_State *L);
int entityRemoveComponent(lua_State *L);
int entityHasComponent(lua_State *L);

extern const luaL_Reg kTweenMethods[];
extern const luaL_Reg kTweenFunctions[];
extern const luaL_Reg kUiFunctions[];
extern const luaL_Reg kAudioFunctions[];
extern const luaL_Reg kInputFunctions[];
extern const luaL_Reg kEntityMethods[];

} // namespace kaira::runtime::detail
