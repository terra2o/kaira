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

inline constexpr const char *kNodeMetatable = "kaira.Node";
inline constexpr const char *kTweenMetatable = "kaira.Tween";
inline constexpr const char *kEngineRegistryKey = "kaira.ScriptEngine";

struct NodeUserdata {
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
NodeUserdata *checkNode(lua_State *L, int index);
void pushNode(lua_State *L, RuntimeScene *scene, entt::entity entity);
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

// node methods defined in script_engine.cpp / script_bindings_components.cpp
int nodeDestroy(lua_State *L);
int nodeIsValid(lua_State *L);
int nodeGetParent(lua_State *L);
int nodeConnectSignal(lua_State *L);
int nodeDisconnectSignal(lua_State *L);
int nodeEmitSignal(lua_State *L);
int sceneCreateNode(lua_State *L);
int nodeAddComponent(lua_State *L);
int nodeRemoveComponent(lua_State *L);
int nodeHasComponent(lua_State *L);

extern const luaL_Reg kTweenMethods[];
extern const luaL_Reg kTweenFunctions[];
extern const luaL_Reg kUiFunctions[];
extern const luaL_Reg kAudioFunctions[];
extern const luaL_Reg kInputFunctions[];
extern const luaL_Reg kNodeMethods[];

} // namespace kaira::runtime::detail
