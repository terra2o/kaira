// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/script_engine.hpp"

#include "kaira/runtime/audio_engine.hpp"
#include "kaira/runtime/camera2d_helpers.hpp"
#include "kaira/runtime/input.hpp"
#include "kaira/runtime/particle_system.hpp"
#include "kaira/runtime/physics_world.hpp"
#include "kaira/runtime/property_animation.hpp"
#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/sprite_animation.hpp"
#include "kaira/runtime/tween.hpp"
#include "kaira/runtime/ui_context.hpp"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <variant>

namespace kaira::runtime
{

namespace
{

constexpr const char *kNodeMetatable = "kaira.Node";
constexpr const char *kTweenMetatable = "kaira.Tween";
constexpr const char *kEngineRegistryKey = "kaira.ScriptEngine";
constexpr int kMaxExportInspectInstructions = 100000;

int luaExportsHelper(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushvalue(L, 1);
    lua_setfield(L, lua_upvalueindex(1), "exports");
    return 0;
}

void installExportsHelper(lua_State *L, int envIndex)
{
    lua_pushvalue(L, envIndex);
    lua_pushcclosure(L, luaExportsHelper, 1);
    lua_setfield(L, envIndex, "exports");
}

void exportInspectHook(lua_State *L, lua_Debug *)
{
    luaL_error(L, "script export inspection exceeded instruction limit");
}

void pushOverrideValue(lua_State *L, const shared::OverrideValue &value)
{
    std::visit(
        [L](const auto &v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, bool>) {
                lua_pushboolean(L, v ? 1 : 0);
            } else if constexpr (std::is_same_v<T, int>) {
                lua_pushinteger(L, v);
            } else if constexpr (std::is_same_v<T, float>) {
                lua_pushnumber(L, static_cast<lua_Number>(v));
            } else if constexpr (std::is_same_v<T, shared::Vec2>) {
                lua_createtable(L, 2, 0);
                lua_pushnumber(L, static_cast<lua_Number>(v.x));
                lua_rawseti(L, -2, 1);
                lua_pushnumber(L, static_cast<lua_Number>(v.y));
                lua_rawseti(L, -2, 2);
            } else if constexpr (std::is_same_v<T, shared::Vec4>) {
                lua_createtable(L, 4, 0);
                lua_pushnumber(L, static_cast<lua_Number>(v.x));
                lua_rawseti(L, -2, 1);
                lua_pushnumber(L, static_cast<lua_Number>(v.y));
                lua_rawseti(L, -2, 2);
                lua_pushnumber(L, static_cast<lua_Number>(v.z));
                lua_rawseti(L, -2, 3);
                lua_pushnumber(L, static_cast<lua_Number>(v.w));
                lua_rawseti(L, -2, 4);
            } else if constexpr (std::is_same_v<T, std::string>) {
                lua_pushlstring(L, v.data(), v.size());
            }
        },
        value);
}

bool readVecFromTable(lua_State *L, int index, int count, float *outValues)
{
    const int absIndex = lua_absindex(L, index);
    if (!lua_istable(L, absIndex)) {
        return false;
    }
    const lua_Unsigned len = lua_rawlen(L, absIndex);
    if (len != static_cast<lua_Unsigned>(count)) {
        return false;
    }
    for (int i = 0; i < count; ++i) {
        lua_rawgeti(L, absIndex, i + 1);
        if (!lua_isnumber(L, -1)) {
            lua_pop(L, 1);
            return false;
        }
        outValues[i] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
    }
    return true;
}

bool readPropertyType(const std::string &name, ScriptPropertyType &outType)
{
    if (name == "bool" || name == "boolean") {
        outType = ScriptPropertyType::Bool;
        return true;
    }
    if (name == "int" || name == "integer") {
        outType = ScriptPropertyType::Int;
        return true;
    }
    if (name == "float" || name == "number") {
        outType = ScriptPropertyType::Float;
        return true;
    }
    if (name == "vec2") {
        outType = ScriptPropertyType::Vec2;
        return true;
    }
    if (name == "vec4") {
        outType = ScriptPropertyType::Vec4;
        return true;
    }
    if (name == "color") {
        outType = ScriptPropertyType::Color;
        return true;
    }
    if (name == "string") {
        outType = ScriptPropertyType::String;
        return true;
    }
    return false;
}

bool readDefaultValue(lua_State *L, int index, ScriptPropertyType type, shared::OverrideValue &outValue)
{
    const int absIndex = lua_absindex(L, index);
    switch (type) {
    case ScriptPropertyType::Bool:
        if (!lua_isboolean(L, absIndex)) {
            return false;
        }
        outValue = lua_toboolean(L, absIndex) != 0;
        return true;
    case ScriptPropertyType::Int:
        if (!lua_isnumber(L, absIndex)) {
            return false;
        }
        outValue = static_cast<int>(lua_tointeger(L, absIndex));
        return true;
    case ScriptPropertyType::Float:
        if (!lua_isnumber(L, absIndex)) {
            return false;
        }
        outValue = static_cast<float>(lua_tonumber(L, absIndex));
        return true;
    case ScriptPropertyType::Vec2: {
        float v[2]{0.0f, 0.0f};
        if (!readVecFromTable(L, absIndex, 2, v)) {
            return false;
        }
        outValue = shared::Vec2{v[0], v[1]};
        return true;
    }
    case ScriptPropertyType::Vec4:
    case ScriptPropertyType::Color: {
        float v[4]{1.0f, 1.0f, 1.0f, 1.0f};
        if (!readVecFromTable(L, absIndex, 4, v)) {
            return false;
        }
        outValue = shared::Vec4{v[0], v[1], v[2], v[3]};
        return true;
    }
    case ScriptPropertyType::String:
        if (!lua_isstring(L, absIndex)) {
            return false;
        }
        outValue = std::string(lua_tostring(L, absIndex));
        return true;
    }
    return false;
}

bool isDescriptorTable(lua_State *L, int index)
{
    const int absIndex = lua_absindex(L, index);
    if (!lua_istable(L, absIndex)) {
        return false;
    }
    lua_getfield(L, absIndex, "type");
    const bool hasType = !lua_isnil(L, -1);
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "default");
    const bool hasDefault = !lua_isnil(L, -1);
    lua_pop(L, 1);

    return hasType || hasDefault;
}

bool inferTypeAndValue(lua_State *L, int index, ScriptPropertyType &outType, shared::OverrideValue &outValue)
{
    const int absIndex = lua_absindex(L, index);
    const int luaType = lua_type(L, absIndex);
    if (luaType == LUA_TBOOLEAN) {
        outType = ScriptPropertyType::Bool;
        outValue = lua_toboolean(L, absIndex) != 0;
        return true;
    }
    if (luaType == LUA_TNUMBER) {
        if (lua_isinteger(L, absIndex)) {
            outType = ScriptPropertyType::Int;
            outValue = static_cast<int>(lua_tointeger(L, absIndex));
        } else {
            outType = ScriptPropertyType::Float;
            outValue = static_cast<float>(lua_tonumber(L, absIndex));
        }
        return true;
    }
    if (luaType == LUA_TSTRING) {
        outType = ScriptPropertyType::String;
        outValue = std::string(lua_tostring(L, absIndex));
        return true;
    }
    if (luaType == LUA_TTABLE) {
        float v4[4]{};
        if (readVecFromTable(L, absIndex, 4, v4)) {
            outType = ScriptPropertyType::Vec4;
            outValue = shared::Vec4{v4[0], v4[1], v4[2], v4[3]};
            return true;
        }
        float v2[2]{};
        if (readVecFromTable(L, absIndex, 2, v2)) {
            outType = ScriptPropertyType::Vec2;
            outValue = shared::Vec2{v2[0], v2[1]};
            return true;
        }
    }
    return false;
}

bool parseDescriptorTable(lua_State *L, int index, const std::string &name, ScriptExportDescriptor &outDesc, std::string &outError)
{
    const int absIndex = lua_absindex(L, index);
    outDesc.name = name;

    bool hasExplicitType = false;
    lua_getfield(L, absIndex, "type");
    if (lua_isstring(L, -1)) {
        const std::string typeName = lua_tostring(L, -1);
        if (!readPropertyType(typeName, outDesc.type)) {
            lua_pop(L, 1);
            outError = "unknown export type '" + typeName + "' for '" + name + "'";
            return false;
        }
        hasExplicitType = true;
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "default");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        outError = "missing default value for export '" + name + "'";
        return false;
    }
    if (hasExplicitType) {
        if (!readDefaultValue(L, -1, outDesc.type, outDesc.defaultValue)) {
            lua_pop(L, 1);
            outError = "default value does not match declared type for export '" + name + "'";
            return false;
        }
    } else if (!inferTypeAndValue(L, -1, outDesc.type, outDesc.defaultValue)) {
        lua_pop(L, 1);
        outError = "unsupported default value type for export '" + name + "'";
        return false;
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "label");
    if (lua_isstring(L, -1)) {
        outDesc.label = lua_tostring(L, -1);
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "min");
    if (lua_isnumber(L, -1)) {
        outDesc.hasMin = true;
        outDesc.minValue = static_cast<double>(lua_tonumber(L, -1));
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "max");
    if (lua_isnumber(L, -1)) {
        outDesc.hasMax = true;
        outDesc.maxValue = static_cast<double>(lua_tonumber(L, -1));
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "step");
    if (lua_isnumber(L, -1)) {
        outDesc.hasStep = true;
        outDesc.step = static_cast<double>(lua_tonumber(L, -1));
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "order");
    if (lua_isinteger(L, -1)) {
        outDesc.hasOrder = true;
        outDesc.order = static_cast<int>(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "asset");
    if (lua_isstring(L, -1)) {
        outDesc.assetHint = lua_tostring(L, -1);
    } else if (lua_isboolean(L, -1) && lua_toboolean(L, -1) != 0) {
        outDesc.assetHint = "file";
    }
    lua_pop(L, 1);

    lua_getfield(L, absIndex, "enum");
    if (lua_istable(L, -1)) {
        const lua_Unsigned len = lua_rawlen(L, -1);
        for (lua_Unsigned i = 1; i <= len; ++i) {
            lua_rawgeti(L, -1, static_cast<lua_Integer>(i));
            if (lua_isstring(L, -1)) {
                outDesc.enumOptions.emplace_back(lua_tostring(L, -1));
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    return true;
}

void mergeExportDefaultsIntoProps(lua_State *L, int envIndex)
{
    const int absEnv = lua_absindex(L, envIndex);
    lua_getfield(L, absEnv, "exports");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }

    lua_getfield(L, absEnv, "props");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, absEnv, "props");
    }

    const int exportsIdx = lua_absindex(L, -2);
    const int propsIdx = lua_absindex(L, -1);

    lua_pushnil(L);
    while (lua_next(L, exportsIdx) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING) {
            lua_pop(L, 1);
            continue;
        }
        const char *key = lua_tostring(L, -2);
        lua_getfield(L, propsIdx, key);
        const bool alreadySet = !lua_isnil(L, -1);
        lua_pop(L, 1);

        if (!alreadySet) {
            if (isDescriptorTable(L, -1)) {
                lua_getfield(L, -1, "default");
                if (!lua_isnil(L, -1)) {
                    lua_setfield(L, propsIdx, key);
                } else {
                    lua_pop(L, 1);
                }
            } else {
                lua_pushvalue(L, -1);
                lua_setfield(L, propsIdx, key);
            }
        }
        lua_pop(L, 1);
    }

    lua_pop(L, 2);
}

void openRestrictedLibs(lua_State *L)
{
    luaL_requiref(L, "_G", luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);

    // strip file/code loading helpers during static export inspection
    const char *blocked[] = {"dofile", "loadfile", "load", "require", "collectgarbage"};
    for (const char *name : blocked) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
}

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

EngineBridge *getBridge(lua_State *L);
NodeUserdata *checkNode(lua_State *L, int index);

TweenUserdata *checkTween(lua_State *L, int index)
{
    return static_cast<TweenUserdata *>(luaL_checkudata(L, index, kTweenMetatable));
}

void pushTween(lua_State *L, TweenId id)
{
    auto *ud = static_cast<TweenUserdata *>(lua_newuserdata(L, sizeof(TweenUserdata)));
    ud->id = id;
    luaL_getmetatable(L, kTweenMetatable);
    lua_setmetatable(L, -2);
}

std::shared_ptr<Tween> resolveTween(lua_State *L, int index)
{
    const auto *ud = checkTween(L, index);
    auto *bridge = getBridge(L);
    if (!bridge || !bridge->tweens || !*bridge->tweens || ud->id == kInvalidTweenId) {
        return nullptr;
    }
    return (*bridge->tweens)->findTween(ud->id);
}

bool readEaseArgument(lua_State *L, int index, EaseType &outEase)
{
    if (lua_isnoneornil(L, index)) {
        return false;
    }
    if (lua_isinteger(L, index)) {
        const auto val = lua_tointeger(L, index);
        if (val >= static_cast<lua_Integer>(EaseType::Linear) && val <= static_cast<lua_Integer>(EaseType::BounceOut)) {
            outEase = static_cast<EaseType>(val);
            return true;
        }
        return false;
    }
    if (lua_isstring(L, index)) {
        return easeTypeFromString(lua_tostring(L, index), outEase);
    }
    return false;
}

bool readTweenTargetValue(lua_State *L, int index, std::string_view path, shared::OverrideValue &outValue)
{
    if (path == "pos" || path == "scale") {
        float v[2] = {};
        if (!readVecFromTable(L, index, 2, v)) {
            return false;
        }
        outValue = shared::Vec2{v[0], v[1]};
        return true;
    }
    if (path == "rot") {
        if (!lua_isnumber(L, index)) {
            return false;
        }
        outValue = static_cast<float>(lua_tonumber(L, index));
        return true;
    }
    if (path == "sprite.color") {
        float v[4] = {};
        if (!readVecFromTable(L, index, 4, v)) {
            return false;
        }
        outValue = shared::Vec4{v[0], v[1], v[2], v[3]};
        return true;
    }
    if (path.starts_with("script.")) {
        if (lua_isnumber(L, index)) {
            outValue = static_cast<float>(lua_tonumber(L, index));
            return true;
        }
        float v2[2] = {};
        if (readVecFromTable(L, index, 2, v2)) {
            outValue = shared::Vec2{v2[0], v2[1]};
            return true;
        }
        float v4[4] = {};
        if (readVecFromTable(L, index, 4, v4)) {
            outValue = shared::Vec4{v4[0], v4[1], v4[2], v4[3]};
            return true;
        }
    }
    return false;
}

Tween::Callback makeLuaTweenCallback(lua_State *L, int funcIndex)
{
    luaL_checktype(L, funcIndex, LUA_TFUNCTION);
    auto *bridge = getBridge(L);
    if (!bridge || !bridge->luaTweenRefs) {
        return {};
    }

    lua_pushvalue(L, funcIndex);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    auto *refs = bridge->luaTweenRefs;
    auto *log = bridge->log;
    refs->insert(ref);

    auto refGuard = std::shared_ptr<int>(new int(ref), [L, refs](int *ptr) {
        const int storedRef = *ptr;
        delete ptr;
        const auto it = refs->find(storedRef);
        if (it != refs->end()) {
            luaL_unref(L, LUA_REGISTRYINDEX, storedRef);
            refs->erase(it);
        }
    });

    return [L, refs, log, refGuard]() {
        if (!refGuard || refs->find(*refGuard) == refs->end()) {
            return;
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, *refGuard);
        if (!lua_isfunction(L, -1)) {
            lua_pop(L, 1);
            return;
        }
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
            if (log && *log) {
                (*log)(ScriptLogLevel::Error, std::string("lua error in tween callback: ") + lua_tostring(L, -1));
            }
            lua_pop(L, 1);
        }
    };
}

int tweenPropertyLua(lua_State *L)
{
    auto tw = resolveTween(L, 1);
    const auto *node = checkNode(L, 2);
    const char *pathCStr = luaL_checkstring(L, 3);
    const double duration = luaL_checknumber(L, 5);

    if (!tw || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushvalue(L, 1);
        return 1;
    }

    const std::string_view path(pathCStr);
    shared::OverrideValue target;
    if (!readTweenTargetValue(L, 4, path, target)) {
        return luaL_error(L, "invalid target value for tween property '%s'", pathCStr);
    }

    auto *bridge = getBridge(L);
    ScriptEngine *scripts = bridge ? bridge->self : nullptr;
    EaseType ease = EaseType::Linear;
    if (readEaseArgument(L, 6, ease)) {
        tw->tweenProperty(*node->scene, node->entity, path, target, duration, ease, scripts);
    } else {
        tw->tweenProperty(*node->scene, node->entity, path, target, duration, scripts);
    }

    lua_pushvalue(L, 1);
    return 1;
}

int tweenIntervalLua(lua_State *L)
{
    if (auto tw = resolveTween(L, 1)) {
        tw->tweenInterval(luaL_checknumber(L, 2));
    }
    lua_pushvalue(L, 1);
    return 1;
}

int tweenCallbackLua(lua_State *L)
{
    if (auto tw = resolveTween(L, 1)) {
        tw->tweenCallback(makeLuaTweenCallback(L, 2));
    } else {
        luaL_checktype(L, 2, LUA_TFUNCTION);
    }
    lua_pushvalue(L, 1);
    return 1;
}

int tweenParallelLua(lua_State *L)
{
    if (auto tw = resolveTween(L, 1)) {
        tw->parallel();
    }
    lua_pushvalue(L, 1);
    return 1;
}

int tweenSetEaseLua(lua_State *L)
{
    EaseType ease = EaseType::Linear;
    if (!readEaseArgument(L, 2, ease)) {
        return luaL_error(L, "invalid easing type");
    }
    if (auto tw = resolveTween(L, 1)) {
        tw->setEase(ease);
    }
    lua_pushvalue(L, 1);
    return 1;
}

int tweenSetLoopsLua(lua_State *L)
{
    const int loops = static_cast<int>(luaL_checkinteger(L, 2));
    if (auto tw = resolveTween(L, 1)) {
        tw->setLoops(loops);
    }
    lua_pushvalue(L, 1);
    return 1;
}

int tweenOnCompleteLua(lua_State *L)
{
    if (auto tw = resolveTween(L, 1)) {
        tw->onComplete(makeLuaTweenCallback(L, 2));
    } else {
        luaL_checktype(L, 2, LUA_TFUNCTION);
    }
    lua_pushvalue(L, 1);
    return 1;
}

int tweenPauseLua(lua_State *L)
{
    if (auto tw = resolveTween(L, 1)) {
        tw->pause();
    }
    return 0;
}

int tweenResumeLua(lua_State *L)
{
    if (auto tw = resolveTween(L, 1)) {
        tw->resume();
    }
    return 0;
}

int tweenKillLua(lua_State *L)
{
    const auto *ud = checkTween(L, 1);
    auto *bridge = getBridge(L);
    if (bridge && bridge->tweens && *bridge->tweens && ud->id != kInvalidTweenId) {
        (*bridge->tweens)->kill(ud->id);
    }
    return 0;
}

int tweenIsRunningLua(lua_State *L)
{
    const auto tw = resolveTween(L, 1);
    lua_pushboolean(L, tw && tw->isRunning() ? 1 : 0);
    return 1;
}

int tweenIsFinishedLua(lua_State *L)
{
    const auto tw = resolveTween(L, 1);
    lua_pushboolean(L, (!tw || tw->isFinished()) ? 1 : 0);
    return 1;
}

int tweenIsPausedLua(lua_State *L)
{
    const auto tw = resolveTween(L, 1);
    lua_pushboolean(L, tw && tw->isPaused() ? 1 : 0);
    return 1;
}

int luaTweenCreate(lua_State *L)
{
    auto *bridge = getBridge(L);
    if (!bridge || !bridge->tweens || !*bridge->tweens) {
        lua_pushnil(L);
        return 1;
    }
    const auto tw = (*bridge->tweens)->createTween();
    pushTween(L, tw->id());
    return 1;
}

const luaL_Reg kTweenMethods[] = {
    {"property", tweenPropertyLua},
    {"interval", tweenIntervalLua},
    {"callback", tweenCallbackLua},
    {"parallel", tweenParallelLua},
    {"setEase", tweenSetEaseLua},
    {"setLoops", tweenSetLoopsLua},
    {"onComplete", tweenOnCompleteLua},
    {"pause", tweenPauseLua},
    {"resume", tweenResumeLua},
    {"kill", tweenKillLua},
    {"isRunning", tweenIsRunningLua},
    {"isFinished", tweenIsFinishedLua},
    {"isPaused", tweenIsPausedLua},
    {nullptr, nullptr},
};

void pushUiValue(lua_State *L, const UiValue &value)
{
    std::visit(
        [L](const auto &v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::monostate>) {
                lua_pushnil(L);
            } else if constexpr (std::is_same_v<T, bool>) {
                lua_pushboolean(L, v ? 1 : 0);
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                lua_pushinteger(L, static_cast<lua_Integer>(v));
            } else if constexpr (std::is_same_v<T, double>) {
                lua_pushnumber(L, static_cast<lua_Number>(v));
            } else {
                lua_pushlstring(L, v.data(), v.size());
            }
        },
        value);
}

UiValue readUiValue(lua_State *L, int index)
{
    const int absIndex = lua_absindex(L, index);
    switch (lua_type(L, absIndex)) {
    case LUA_TNIL:
    case LUA_TNONE:
        return std::monostate{};
    case LUA_TBOOLEAN:
        return lua_toboolean(L, absIndex) != 0;
    case LUA_TNUMBER:
        if (lua_isinteger(L, absIndex)) {
            return static_cast<std::int64_t>(lua_tointeger(L, absIndex));
        }
        return static_cast<double>(lua_tonumber(L, absIndex));
    case LUA_TSTRING: {
        std::size_t len = 0;
        const char *str = lua_tolstring(L, absIndex, &len);
        return std::string(str, len);
    }
    default:
        return std::monostate{};
    }
}

UiContext *getUiContext(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    return (bridge && bridge->ui) ? *bridge->ui : nullptr;
}

int luaUiLoad(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    UiContext *ui = getUiContext(L);
    if (!ui) {
        lua_pushinteger(L, 0);
        return 1;
    }
    const UiDocumentHandle handle = ui->loadDocumentFromFile(path);
    lua_pushinteger(L, static_cast<lua_Integer>(handle.id));
    return 1;
}

int luaUiLoadMemory(lua_State *L)
{
    std::size_t len = 0;
    const char *rml = luaL_checklstring(L, 1, &len);
    const char *sourceUrl = luaL_optstring(L, 2, "memory.rml");
    UiContext *ui = getUiContext(L);
    if (!ui) {
        lua_pushinteger(L, 0);
        return 1;
    }
    const UiDocumentHandle handle = ui->loadDocumentFromMemory(std::string_view(rml, len), sourceUrl);
    lua_pushinteger(L, static_cast<lua_Integer>(handle.id));
    return 1;
}

int luaUiUnload(lua_State *L)
{
    const auto id = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    UiContext *ui = getUiContext(L);
    lua_pushboolean(L, (ui && ui->unloadDocument(UiDocumentHandle{id})) ? 1 : 0);
    return 1;
}

int luaUiShow(lua_State *L)
{
    const auto id = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    UiContext *ui = getUiContext(L);
    lua_pushboolean(L, (ui && ui->setDocumentVisible(UiDocumentHandle{id}, true)) ? 1 : 0);
    return 1;
}

int luaUiHide(lua_State *L)
{
    const auto id = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    UiContext *ui = getUiContext(L);
    lua_pushboolean(L, (ui && ui->setDocumentVisible(UiDocumentHandle{id}, false)) ? 1 : 0);
    return 1;
}

int luaUiClear(lua_State *L)
{
    if (UiContext *ui = getUiContext(L)) {
        ui->clearDocuments();
    }
    return 0;
}

int luaUiLoadFont(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const bool fallback = lua_toboolean(L, 2) != 0;
    UiContext *ui = getUiContext(L);
    lua_pushboolean(L, (ui && ui->loadFontFaceFromFile(path, fallback)) ? 1 : 0);
    return 1;
}

int luaUiSetDefaultTheme(lua_State *L)
{
    const bool enabled = lua_toboolean(L, 1) != 0;
    if (UiContext *ui = getUiContext(L)) {
        ui->setDefaultThemeEnabled(enabled);
    }
    return 0;
}

int luaUiCreateModel(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    UiContext *ui = getUiContext(L);
    if (!ui || !ui->createDataModel(name)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (lua_istable(L, 2)) {
        lua_pushnil(L);
        while (lua_next(L, 2) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING) {
                const char *key = lua_tostring(L, -2);
                ui->setDataModelValue(name, key, readUiValue(L, -1));
            }
            lua_pop(L, 1);
        }
    }
    lua_pushboolean(L, 1);
    return 1;
}

int luaUiRemoveModel(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    UiContext *ui = getUiContext(L);
    lua_pushboolean(L, (ui && ui->removeDataModel(name)) ? 1 : 0);
    return 1;
}

int luaUiHasModel(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    UiContext *ui = getUiContext(L);
    lua_pushboolean(L, (ui && ui->hasDataModel(name)) ? 1 : 0);
    return 1;
}

int luaUiSet(lua_State *L)
{
    const char *modelName = luaL_checkstring(L, 1);
    const char *key = luaL_checkstring(L, 2);
    UiContext *ui = getUiContext(L);
    if (!ui) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const UiValue value = readUiValue(L, 3);
    lua_pushboolean(L, ui->setDataModelValue(modelName, key, value) ? 1 : 0);
    return 1;
}

int luaUiGet(lua_State *L)
{
    const char *modelName = luaL_checkstring(L, 1);
    const char *key = luaL_checkstring(L, 2);
    UiContext *ui = getUiContext(L);
    if (!ui) {
        lua_pushnil(L);
        return 1;
    }
    const std::optional<UiValue> value = ui->getDataModelValue(modelName, key);
    if (!value.has_value()) {
        lua_pushnil(L);
        return 1;
    }
    pushUiValue(L, *value);
    return 1;
}

int luaUiBindEvent(lua_State *L)
{
    const char *modelName = luaL_checkstring(L, 1);
    const char *eventName = luaL_checkstring(L, 2);
    UiContext *ui = getUiContext(L);
    lua_pushboolean(L, (ui && ui->bindDataModelEvent(modelName, eventName)) ? 1 : 0);
    return 1;
}

int luaUiOn(lua_State *L)
{
    const char *eventName = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);

    EngineBridge *bridge = getBridge(L);
    UiContext *ui = (bridge && bridge->ui) ? *bridge->ui : nullptr;
    if (!ui) {
        lua_pushinteger(L, static_cast<lua_Integer>(kInvalidUiEventSubscriptionId));
        return 1;
    }

    lua_pushvalue(L, 2);
    const int fnRef = luaL_ref(L, LUA_REGISTRYINDEX);
    const std::string eventCopy(eventName);

    const uint64_t subId = ui->subscribeEvent(eventCopy, [L, bridge, fnRef, eventCopy](std::string_view /*name*/, std::span<const UiValue> args) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, fnRef);
        if (!lua_isfunction(L, -1)) {
            lua_pop(L, 1);
            return;
        }
        for (const UiValue &arg : args) {
            pushUiValue(L, arg);
        }
        if (lua_pcall(L, static_cast<int>(args.size()), 0, 0) != LUA_OK) {
            if (bridge && bridge->log && *bridge->log) {
                const char *err = lua_tostring(L, -1);
                (*bridge->log)(ScriptLogLevel::Error, "lua error in ui event '" + eventCopy + "': " + (err ? err : "(non-string error)"));
            }
            lua_pop(L, 1);
        }
    });

    if (subId == kInvalidUiEventSubscriptionId) {
        luaL_unref(L, LUA_REGISTRYINDEX, fnRef);
    } else if (bridge->luaUiEventRefs) {
        bridge->luaUiEventRefs->emplace(subId, fnRef);
    }

    lua_pushinteger(L, static_cast<lua_Integer>(subId));
    return 1;
}

int luaUiOff(lua_State *L)
{
    const auto subId = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    EngineBridge *bridge = getBridge(L);
    UiContext *ui = (bridge && bridge->ui) ? *bridge->ui : nullptr;
    const bool removed = ui && ui->unsubscribeEvent(subId);
    if (bridge && bridge->luaUiEventRefs) {
        if (const auto it = bridge->luaUiEventRefs->find(subId); it != bridge->luaUiEventRefs->end()) {
            luaL_unref(L, LUA_REGISTRYINDEX, it->second);
            bridge->luaUiEventRefs->erase(it);
        }
    }
    lua_pushboolean(L, removed ? 1 : 0);
    return 1;
}

int luaUiEmit(lua_State *L)
{
    const char *eventName = luaL_checkstring(L, 1);
    UiContext *ui = getUiContext(L);
    if (!ui) {
        return 0;
    }

    const int top = lua_gettop(L);
    std::vector<UiValue> args;
    if (top > 1) {
        args.reserve(static_cast<std::size_t>(top - 1));
        for (int i = 2; i <= top; ++i) {
            args.push_back(readUiValue(L, i));
        }
    }
    ui->emitEvent(eventName, args);
    return 0;
}

const luaL_Reg kUiFunctions[] = {
    {"load", luaUiLoad},
    {"loadMemory", luaUiLoadMemory},
    {"unload", luaUiUnload},
    {"show", luaUiShow},
    {"hide", luaUiHide},
    {"clear", luaUiClear},
    {"loadFont", luaUiLoadFont},
    {"setDefaultTheme", luaUiSetDefaultTheme},
    {"createModel", luaUiCreateModel},
    {"removeModel", luaUiRemoveModel},
    {"hasModel", luaUiHasModel},
    {"set", luaUiSet},
    {"get", luaUiGet},
    {"bindEvent", luaUiBindEvent},
    {"on", luaUiOn},
    {"off", luaUiOff},
    {"emit", luaUiEmit},
    {nullptr, nullptr},
};

const luaL_Reg kTweenFunctions[] = {
    {"create", luaTweenCreate},
    {nullptr, nullptr},
};

AudioEngine *getAudioEngine(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    return (bridge && bridge->audio) ? *bridge->audio : nullptr;
}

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
                             std::string_view bus = "Master")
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

EngineBridge *getBridge(lua_State *L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, kEngineRegistryKey);
    auto *bridge = static_cast<EngineBridge *>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return bridge;
}

NodeUserdata *checkNode(lua_State *L, int index)
{
    return static_cast<NodeUserdata *>(luaL_checkudata(L, index, kNodeMetatable));
}

void pushNode(lua_State *L, RuntimeScene *scene, entt::entity entity)
{
    auto *ud = static_cast<NodeUserdata *>(lua_newuserdata(L, sizeof(NodeUserdata)));
    ud->scene = scene;
    ud->entity = entity;
    luaL_getmetatable(L, kNodeMetatable);
    lua_setmetatable(L, -2);
}

int nodeGetId(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushinteger(L, 0);
        return 1;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    lua_pushinteger(L, id ? static_cast<lua_Integer>(id->id) : 0);
    return 1;
}

int nodeGetName(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushstring(L, "");
        return 1;
    }
    const auto *name = node->scene->registry().try_get<NameComponent>(node->entity);
    lua_pushstring(L, name ? name->name.c_str() : "");
    return 1;
}

int nodeGetPosition(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    if (!tr) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    lua_pushnumber(L, tr->local.position.x);
    lua_pushnumber(L, tr->local.position.y);
    return 2;
}

int nodeGetWorldPosition(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    if (const auto *world = node->scene->registry().try_get<WorldTransformComponent>(node->entity)) {
        lua_pushnumber(L, world->world[2][0]);
        lua_pushnumber(L, world->world[2][1]);
        return 2;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    lua_pushnumber(L, tr ? tr->local.position.x : 0.0);
    lua_pushnumber(L, tr ? tr->local.position.y : 0.0);
    return 2;
}

void syncNodeBodyTransform(lua_State *L, const NodeUserdata *node)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    if (!id || !(*bridge->physics)->hasBody(id->id)) {
        return;
    }
    node->scene->updateWorldTransforms();
    if (const auto *world = node->scene->registry().try_get<WorldTransformComponent>(node->entity)) {
        const shared::Vec2 worldPos{world->world[2][0], world->world[2][1]};
        const float worldRot = std::atan2(world->world[0][1], world->world[0][0]);
        (*bridge->physics)->setBodyTransform(id->id, worldPos, worldRot);
    } else if (const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
        (*bridge->physics)->setBodyTransform(id->id, tr->local.position, tr->local.rotation);
    }
}

int nodeSetPosition(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
            tr->local.position.x = x;
            tr->local.position.y = y;
            syncNodeBodyTransform(L, node);
        }
    }
    return 0;
}

int nodeGetRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        return 1;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    lua_pushnumber(L, tr ? tr->local.rotation : 0.0);
    return 1;
}

int nodeSetRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto radians = static_cast<float>(luaL_checknumber(L, 2));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
            tr->local.rotation = radians;
            syncNodeBodyTransform(L, node);
        }
    }
    return 0;
}

int nodeGetScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 1.0);
        lua_pushnumber(L, 1.0);
        return 2;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    if (!tr) {
        lua_pushnumber(L, 1.0);
        lua_pushnumber(L, 1.0);
        return 2;
    }
    lua_pushnumber(L, tr->local.scale.x);
    lua_pushnumber(L, tr->local.scale.y);
    return 2;
}

int nodeSetScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
            tr->local.scale.x = x;
            tr->local.scale.y = y;
        }
    }
    return 0;
}

int nodeSetColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto r = static_cast<float>(luaL_checknumber(L, 2));
    const auto g = static_cast<float>(luaL_checknumber(L, 3));
    const auto b = static_cast<float>(luaL_checknumber(L, 4));
    const auto a = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->color = {r, g, b, a};
        }
    }
    return 0;
}

int nodeGetColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            lua_pushnumber(L, sprite->color.x);
            lua_pushnumber(L, sprite->color.y);
            lua_pushnumber(L, sprite->color.z);
            lua_pushnumber(L, sprite->color.w);
            return 4;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetVisible(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool visible = lua_toboolean(L, 2) != 0;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *sprite = registry.try_get<SpriteComponent>(node->entity)) {
            sprite->visible = visible;
        }
        if (auto *tilemap = registry.try_get<TilemapComponent>(node->entity)) {
            tilemap->visible = visible;
        }
    }
    return 0;
}

int nodeIsVisible(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool visible = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *sprite = registry.try_get<SpriteComponent>(node->entity)) {
            visible = sprite->visible;
        } else if (const auto *tilemap = registry.try_get<TilemapComponent>(node->entity)) {
            visible = tilemap->visible;
        }
    }
    lua_pushboolean(L, visible ? 1 : 0);
    return 1;
}

int nodeSetFlipX(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool flipX = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->flipX = flipX;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetFlipX(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool flipX = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            flipX = sprite->flipX;
        }
    }
    lua_pushboolean(L, flipX ? 1 : 0);
    return 1;
}

int nodeSetFlipY(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool flipY = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->flipY = flipY;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetFlipY(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool flipY = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            flipY = sprite->flipY;
        }
    }
    lua_pushboolean(L, flipY ? 1 : 0);
    return 1;
}

int nodeSetSpriteSize(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto w = static_cast<float>(luaL_checknumber(L, 2));
    const auto h = static_cast<float>(luaL_checknumber(L, 3));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->size = {w, h};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetSpriteSize(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            lua_pushnumber(L, sprite->size.x);
            lua_pushnumber(L, sprite->size.y);
            return 2;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetSpriteLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const int layer = static_cast<int>(luaL_checkinteger(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->layer = layer;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetSpriteLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            lua_pushinteger(L, sprite->layer);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetTexture(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    std::string texturePath;
    if (!lua_isnoneornil(L, 2)) {
        texturePath = luaL_checkstring(L, 2);
    }
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->texturePath = std::move(texturePath);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetTexture(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            if (!sprite->texturePath.empty()) {
                lua_pushlstring(L, sprite->texturePath.data(), sprite->texturePath.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetTilemapTint(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto r = static_cast<float>(luaL_checknumber(L, 2));
    const auto g = static_cast<float>(luaL_checknumber(L, 3));
    const auto b = static_cast<float>(luaL_checknumber(L, 4));
    const auto a = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
            tilemap->tint = {r, g, b, a};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetTilemapTint(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
            lua_pushnumber(L, tilemap->tint.x);
            lua_pushnumber(L, tilemap->tint.y);
            lua_pushnumber(L, tilemap->tint.z);
            lua_pushnumber(L, tilemap->tint.w);
            return 4;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetTilemapBaseLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const int baseLayer = static_cast<int>(luaL_checkinteger(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
            tilemap->baseLayer = baseLayer;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetTilemapBaseLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
            lua_pushinteger(L, tilemap->baseLayer);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetShader(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            if (!sprite->shaderPath.empty()) {
                lua_pushlstring(L, sprite->shaderPath.data(), sprite->shaderPath.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetShader(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    std::string shaderPath;
    if (!lua_isnoneornil(L, 2)) {
        shaderPath = luaL_checkstring(L, 2);
    }
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->shaderPath = std::move(shaderPath);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetShaderParam(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *name = luaL_checkstring(L, 2);
    const int valueArgs = lua_gettop(L) - 2;

    shared::SpriteShaderValue value;
    if (valueArgs == 1) {
        value = static_cast<float>(luaL_checknumber(L, 3));
    } else if (valueArgs == 2) {
        value = shared::Vec2{
            static_cast<float>(luaL_checknumber(L, 3)),
            static_cast<float>(luaL_checknumber(L, 4)),
        };
    } else if (valueArgs == 4) {
        value = shared::Vec4{
            static_cast<float>(luaL_checknumber(L, 3)),
            static_cast<float>(luaL_checknumber(L, 4)),
            static_cast<float>(luaL_checknumber(L, 5)),
            static_cast<float>(luaL_checknumber(L, 6)),
        };
    } else {
        return luaL_error(L, "setShaderParam expects 1 (float), 2 (vec2), or 4 (vec4) numeric values");
    }

    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            for (auto &param : sprite->shaderParams) {
                if (param.name == name) {
                    param.value = value;
                    lua_pushboolean(L, 1);
                    return 1;
                }
            }
            sprite->shaderParams.push_back({name, value});
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetShaderParam(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *name = luaL_checkstring(L, 2);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            for (const auto &param : sprite->shaderParams) {
                if (param.name != name) {
                    continue;
                }
                return std::visit(
                    [L](const auto &v) -> int {
                        using T = std::decay_t<decltype(v)>;
                        if constexpr (std::is_same_v<T, float>) {
                            lua_pushnumber(L, v);
                            return 1;
                        } else if constexpr (std::is_same_v<T, shared::Vec2>) {
                            lua_pushnumber(L, v.x);
                            lua_pushnumber(L, v.y);
                            return 2;
                        } else {
                            lua_pushnumber(L, v.x);
                            lua_pushnumber(L, v.y);
                            lua_pushnumber(L, v.z);
                            lua_pushnumber(L, v.w);
                            return 4;
                        }
                    },
                    param.value);
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeClearShaderParams(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->shaderParams.clear();
        }
    }
    return 0;
}

int nodeSetAtlasRegion(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    const auto width = static_cast<float>(luaL_checknumber(L, 4));
    const auto height = static_cast<float>(luaL_checknumber(L, 5));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->useAtlas = true;
            sprite->atlasRegion = {x, y, width, height};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetAtlasRegion(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity); sprite != nullptr && sprite->useAtlas) {
            lua_pushnumber(L, sprite->atlasRegion.x);
            lua_pushnumber(L, sprite->atlasRegion.y);
            lua_pushnumber(L, sprite->atlasRegion.width);
            lua_pushnumber(L, sprite->atlasRegion.height);
            return 4;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeClearAtlasRegion(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->useAtlas = false;
        }
    }
    return 0;
}

int nodePlayAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *clipName = luaL_checkstring(L, 2);
    const bool restart = lua_toboolean(L, 3) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = playSpriteAnimation(*node->scene, node->entity, clipName, restart);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeStopAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        stopSpriteAnimation(*node->scene, node->entity);
    }
    return 0;
}

int nodePauseAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        pauseSpriteAnimation(*node->scene, node->entity);
    }
    return 0;
}

int nodeSetAnimationFrame(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto frame = static_cast<int>(luaL_checkinteger(L, 2));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        setSpriteAnimationFrame(*node->scene, node->entity, frame);
    }
    return 0;
}

int nodeGetAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *anim = node->scene->registry().try_get<AnimatedSprite2DComponent>(node->entity)) {
            if (!anim->currentClip.empty()) {
                lua_pushlstring(L, anim->currentClip.data(), anim->currentClip.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeIsAnimationPlaying(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool playing = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *anim = node->scene->registry().try_get<AnimatedSprite2DComponent>(node->entity)) {
            playing = anim->playing;
        }
    }
    lua_pushboolean(L, playing ? 1 : 0);
    return 1;
}

int nodeStartParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = startParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeStopParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = stopParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeRestartParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = restartParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeEmitBurst(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const int count = lua_isnoneornil(L, 2) ? -1 : static_cast<int>(luaL_checkinteger(L, 2));
    int spawned = 0;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        spawned = emitParticleBurst(*node->scene, node->entity, count);
    }
    lua_pushinteger(L, spawned);
    return 1;
}

int nodeClearParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = clearParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeIsParticlesEmitting(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool emitting = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *emitter = node->scene->registry().try_get<ParticleEmitter2DComponent>(node->entity)) {
            emitting = emitter->emitting;
        }
    }
    lua_pushboolean(L, emitting ? 1 : 0);
    return 1;
}

int nodeGetParticleCount(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    lua_Integer count = 0;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *emitter = node->scene->registry().try_get<ParticleEmitter2DComponent>(node->entity)) {
            count = static_cast<lua_Integer>(emitter->particles.size());
        }
    }
    lua_pushinteger(L, count);
    return 1;
}

int nodeSetLightEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            point->enabled = enabled;
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            dir->enabled = enabled;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeIsLightEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool enabled = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            enabled = point->enabled;
        } else if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            enabled = dir->enabled;
        }
    }
    lua_pushboolean(L, enabled ? 1 : 0);
    return 1;
}

int nodeSetLightColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float r = static_cast<float>(luaL_checknumber(L, 2));
    const float g = static_cast<float>(luaL_checknumber(L, 3));
    const float b = static_cast<float>(luaL_checknumber(L, 4));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            point->color = {r, g, b, point->color.w};
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            dir->color = {r, g, b, dir->color.w};
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeSetLightIntensity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float intensity = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            point->intensity = intensity;
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            dir->intensity = intensity;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeSetLightRadius(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float radius = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            point->radius = radius;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeSetLightCastShadows(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool castShadows = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            point->castShadows = castShadows;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeGetLightColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->color.x);
            lua_pushnumber(L, point->color.y);
            lua_pushnumber(L, point->color.z);
            return 3;
        }
        if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            lua_pushnumber(L, dir->color.x);
            lua_pushnumber(L, dir->color.y);
            lua_pushnumber(L, dir->color.z);
            return 3;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetLightIntensity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->intensity);
            return 1;
        }
        if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            lua_pushnumber(L, dir->intensity);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetLightRadius(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->radius);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetLightFalloff(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float falloff = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            point->falloff = std::max(0.01f, falloff);
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeGetLightFalloff(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->falloff);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetLightCastShadows(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool castShadows = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            castShadows = point->castShadows;
        }
    }
    lua_pushboolean(L, castShadows ? 1 : 0);
    return 1;
}

int nodeSetOccluderEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *occluder = node->scene->registry().try_get<LightOccluder2DComponent>(node->entity)) {
            occluder->enabled = enabled;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeIsOccluderEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool enabled = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *occluder = node->scene->registry().try_get<LightOccluder2DComponent>(node->entity)) {
            enabled = occluder->enabled;
        }
    }
    lua_pushboolean(L, enabled ? 1 : 0);
    return 1;
}

int nodeSetCameraZoom(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float zoom = static_cast<float>(luaL_checknumber(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            cam->zoom = std::max(0.01f, zoom);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetCameraZoom(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            lua_pushnumber(L, cam->zoom);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetCameraIgnoreRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool ignore = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            cam->ignoreRotation = ignore;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeIsCameraIgnoreRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ignore = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            ignore = cam->ignoreRotation;
        }
    }
    lua_pushboolean(L, ignore ? 1 : 0);
    return 1;
}

int nodeSetCameraPrimary(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool primary = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *cam = registry.try_get<Camera2DComponent>(node->entity)) {
            if (primary) {
                auto view = registry.view<Camera2DComponent>();
                for (const entt::entity other : view) {
                    view.get<Camera2DComponent>(other).primary = false;
                }
            }
            cam->primary = primary;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeIsCameraPrimary(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool primary = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            primary = cam->primary;
        }
    }
    lua_pushboolean(L, primary ? 1 : 0);
    return 1;
}

int nodeSetCameraFollowTarget(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    shared::EntityId targetId = shared::kInvalidEntityId;
    if (!lua_isnoneornil(L, 2)) {
        const auto *targetNode = checkNode(L, 2);
        if (targetNode->scene && targetNode->scene->registry().valid(targetNode->entity)) {
            if (const auto *idComp = targetNode->scene->registry().try_get<IdComponent>(targetNode->entity)) {
                targetId = idComp->id;
            }
        }
    }
    const bool snap = lua_toboolean(L, 3) != 0;
    const bool ok = (node->scene != nullptr) && setCameraFollowTarget(*node->scene, node->entity, targetId, snap);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSnapCameraToTarget(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool ok = (node->scene != nullptr) && snapCameraToTarget(*node->scene, node->entity);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetCameraSmoothing(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    float speed = 5.0f;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            speed = cam->positionSmoothingSpeed;
        }
    }
    if (!lua_isnoneornil(L, 3)) {
        speed = static_cast<float>(luaL_checknumber(L, 3));
    }
    const bool ok = (node->scene != nullptr) && setCameraSmoothing(*node->scene, node->entity, enabled, speed);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetCameraFollowOffset(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const bool ok = (node->scene != nullptr) && setCameraFollowOffset(*node->scene, node->entity, shared::Vec2{x, y});
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetCameraLimits(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    float left = -10000.0f;
    float right = 10000.0f;
    float bottom = -10000.0f;
    float top = 10000.0f;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            left = cam->limitLeft;
            right = cam->limitRight;
            bottom = cam->limitBottom;
            top = cam->limitTop;
        }
    }
    if (!lua_isnoneornil(L, 3)) {
        left = static_cast<float>(luaL_checknumber(L, 3));
    }
    if (!lua_isnoneornil(L, 4)) {
        right = static_cast<float>(luaL_checknumber(L, 4));
    }
    if (!lua_isnoneornil(L, 5)) {
        bottom = static_cast<float>(luaL_checknumber(L, 5));
    }
    if (!lua_isnoneornil(L, 6)) {
        top = static_cast<float>(luaL_checknumber(L, 6));
    }
    const bool ok = (node->scene != nullptr) && setCameraLimits(*node->scene, node->entity, enabled, left, right, bottom, top);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeAddCameraTrauma(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float amount = static_cast<float>(luaL_checknumber(L, 2));
    const bool ok = (node->scene != nullptr) && addCameraTrauma(*node->scene, node->entity, amount);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeShakeCamera(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float offsetMagnitude = static_cast<float>(luaL_checknumber(L, 2));
    const float duration = static_cast<float>(luaL_checknumber(L, 3));
    const float maxRotation = lua_isnoneornil(L, 4) ? 0.0f : static_cast<float>(luaL_checknumber(L, 4));
    const bool ok = (node->scene != nullptr) && triggerCameraShake(*node->scene, node->entity, offsetMagnitude, duration, maxRotation);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeStopCameraShake(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool ok = (node->scene != nullptr) && stopCameraShake(*node->scene, node->entity);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodePlayPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *clipName = luaL_checkstring(L, 2);
    const bool restart = lua_toboolean(L, 3) != 0;
    EngineBridge *bridge = getBridge(L);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = playPropertyAnimation(*node->scene, node->entity, clipName, restart, bridge ? bridge->self : nullptr);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodePausePropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        pausePropertyAnimation(*node->scene, node->entity);
    }
    return 0;
}

int nodeStopPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        stopPropertyAnimation(*node->scene, node->entity, bridge ? bridge->self : nullptr);
    }
    return 0;
}

int nodeSeekPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const double time = static_cast<double>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        seekPropertyAnimation(*node->scene, node->entity, time, bridge ? bridge->self : nullptr);
    }
    return 0;
}

int nodeGetPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            if (!player->currentClip.empty()) {
                lua_pushlstring(L, player->currentClip.data(), player->currentClip.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeIsPropertyAnimationPlaying(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool playing = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            playing = player->playing;
        }
    }
    lua_pushboolean(L, playing ? 1 : 0);
    return 1;
}

int nodeSetPropertyAnimationSpeedScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float scale = static_cast<float>(luaL_checknumber(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            player->speedScale = scale;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetPropertyAnimationSpeedScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            lua_pushnumber(L, player->speedScale);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    if (!id) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const shared::Vec2 vel = (*bridge->physics)->linearVelocity(id->id);
    lua_pushnumber(L, vel.x);
    lua_pushnumber(L, vel.y);
    return 2;
}

int nodeSetVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto vx = static_cast<float>(luaL_checknumber(L, 2));
    const auto vy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->setLinearVelocity(id->id, {vx, vy});
    }
    return 0;
}

int nodeGetAngularVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        return 1;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    const float w = id ? (*bridge->physics)->angularVelocity(id->id) : 0.0f;
    lua_pushnumber(L, w);
    return 1;
}

int nodeSetAngularVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto w = static_cast<float>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->setAngularVelocity(id->id, w);
    }
    return 0;
}

int nodeApplyForce(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto fx = static_cast<float>(luaL_checknumber(L, 2));
    const auto fy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->applyForce(id->id, {fx, fy});
    }
    return 0;
}

int nodeApplyImpulse(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto ix = static_cast<float>(luaL_checknumber(L, 2));
    const auto iy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->applyImpulse(id->id, {ix, iy});
    }
    return 0;
}

int nodeApplyTorque(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto torque = static_cast<float>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->applyTorque(id->id, torque);
    }
    return 0;
}

int nodeMoveAndSlide(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto vx = static_cast<float>(luaL_checknumber(L, 2));
    const auto vy = static_cast<float>(luaL_checknumber(L, 3));
    const auto dt = static_cast<float>(luaL_checknumber(L, 4));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnil(L);
        return 1;
    }
    auto &registry = node->scene->registry();
    const auto *id = registry.try_get<IdComponent>(node->entity);
    if (!id) {
        lua_pushnil(L);
        return 1;
    }
    shared::CharacterBody2DComponent config;
    if (const auto *cb = registry.try_get<CharacterBody2DComponent>(node->entity)) {
        config.motionMode = cb->motionMode;
        config.upDirection = cb->upDirection;
        config.floorMaxAngle = cb->floorMaxAngle;
        config.floorSnapLength = cb->floorSnapLength;
        config.floorStopOnSlope = cb->floorStopOnSlope;
        config.slideOnCeiling = cb->slideOnCeiling;
        config.wallMinSlideAngle = cb->wallMinSlideAngle;
        config.safeMargin = cb->safeMargin;
        config.collisionLayer = cb->collisionLayer;
        config.collisionMask = cb->collisionMask;
    }
    const CharacterMoveResult2D res = (*bridge->physics)->moveAndSlide(id->id, {vx, vy}, dt, config);
    if (auto *tr = registry.try_get<TransformComponent>(node->entity)) {
        shared::Vec2 localPos = res.position;
        if (const auto *hierarchy = registry.try_get<HierarchyComponent>(node->entity); hierarchy != nullptr && hierarchy->parent != shared::kInvalidEntityId) {
            const entt::entity parentEntity = node->scene->findEntity(hierarchy->parent);
            const auto *parentWorld = parentEntity != entt::null ? registry.try_get<WorldTransformComponent>(parentEntity) : nullptr;
            if (parentWorld != nullptr && std::fabs(glm::determinant(parentWorld->world)) > 1e-6f) {
                const shared::Mat3 parentInv = glm::inverse(parentWorld->world);
                const glm::vec3 p = parentInv * glm::vec3(res.position.x, res.position.y, 1.0f);
                localPos = {p.x, p.y};
            }
        }
        tr->local.position = localPos;
        node->scene->updateWorldTransforms();
    }
    lua_createtable(L, 0, 10);
    lua_pushnumber(L, res.position.x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, res.position.y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, res.velocity.x);
    lua_setfield(L, -2, "vx");
    lua_pushnumber(L, res.velocity.y);
    lua_setfield(L, -2, "vy");
    lua_pushboolean(L, res.onFloor ? 1 : 0);
    lua_setfield(L, -2, "onFloor");
    lua_pushboolean(L, res.onWall ? 1 : 0);
    lua_setfield(L, -2, "onWall");
    lua_pushboolean(L, res.onCeiling ? 1 : 0);
    lua_setfield(L, -2, "onCeiling");
    lua_pushnumber(L, res.floorNormal.x);
    lua_setfield(L, -2, "floorNormalX");
    lua_pushnumber(L, res.floorNormal.y);
    lua_setfield(L, -2, "floorNormalY");
    lua_pushnumber(L, res.wallNormal.x);
    lua_setfield(L, -2, "wallNormalX");
    lua_pushnumber(L, res.wallNormal.y);
    lua_setfield(L, -2, "wallNormalY");
    return 1;
}

int nodeIsGrounded(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto distance = static_cast<float>(luaL_optnumber(L, 2, 0.1));
    const auto maxSlopeDegrees = static_cast<float>(luaL_optnumber(L, 3, 60.0));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    const bool grounded = id ? (*bridge->physics)->isGrounded(id->id, distance, maxSlopeDegrees) : false;
    lua_pushboolean(L, grounded ? 1 : 0);
    return 1;
}

int physicsRaycast(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto originX = static_cast<float>(luaL_checknumber(L, 1));
    const auto originY = static_cast<float>(luaL_checknumber(L, 2));
    const auto deltaX = static_cast<float>(luaL_checknumber(L, 3));
    const auto deltaY = static_cast<float>(luaL_checknumber(L, 4));
    if (!bridge || !bridge->physics || !*bridge->physics) {
        lua_pushnil(L);
        return 1;
    }
    const RaycastHit2D hit = (*bridge->physics)->raycastClosest({originX, originY}, {deltaX, deltaY});
    if (!hit.hit) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 6);
    lua_pushinteger(L, static_cast<lua_Integer>(hit.entity));
    lua_setfield(L, -2, "entity");
    lua_pushnumber(L, hit.point.x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, hit.point.y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, hit.normal.x);
    lua_setfield(L, -2, "normalX");
    lua_pushnumber(L, hit.normal.y);
    lua_setfield(L, -2, "normalY");
    lua_pushnumber(L, hit.fraction);
    lua_setfield(L, -2, "fraction");
    return 1;
}

int physicsGetGravity(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const shared::Vec2 g = (*bridge->physics)->gravity();
    lua_pushnumber(L, g.x);
    lua_pushnumber(L, g.y);
    return 2;
}

int physicsSetGravity(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto gx = static_cast<float>(luaL_checknumber(L, 1));
    const auto gy = static_cast<float>(luaL_checknumber(L, 2));
    if (bridge && bridge->physics && *bridge->physics) {
        (*bridge->physics)->setGravity({gx, gy});
    }
    return 0;
}

int luaLog(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const int argCount = lua_gettop(L);
    std::ostringstream oss;
    for (int i = 1; i <= argCount; ++i) {
        if (i > 1) {
            oss << '\t';
        }
        size_t len = 0;
        const char *str = luaL_tolstring(L, i, &len);
        if (str) {
            oss.write(str, static_cast<std::streamsize>(len));
        }
        lua_pop(L, 1);
    }
    if (bridge && bridge->log && *bridge->log) {
        (*bridge->log)(ScriptLogLevel::Info, oss.str());
    }
    return 0;
}

int sceneFindNode(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto id = static_cast<shared::EntityId>(luaL_checkinteger(L, 1));
    if (!bridge || !bridge->scene || !*bridge->scene) {
        lua_pushnil(L);
        return 1;
    }
    const entt::entity entity = (*bridge->scene)->findEntity(id);
    if (entity == entt::null) {
        lua_pushnil(L);
        return 1;
    }
    pushNode(L, *bridge->scene, entity);
    return 1;
}

int sceneFindNodeByName(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const char *targetName = luaL_checkstring(L, 1);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        lua_pushnil(L);
        return 1;
    }
    auto &registry = (*bridge->scene)->registry();
    const auto view = registry.view<NameComponent>();
    for (const entt::entity entity : view) {
        if (view.get<NameComponent>(entity).name == targetName) {
            pushNode(L, *bridge->scene, entity);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int sceneSpawn(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const char *path = luaL_checkstring(L, 1);
    if (!bridge || !bridge->self || !bridge->scene || !*bridge->scene) {
        lua_pushnil(L);
        return 1;
    }

    shared::Transform rootTransform{};
    bool applyRootTransform = false;
    if (lua_isnumber(L, 2) && lua_isnumber(L, 3)) {
        rootTransform.position.x = static_cast<float>(lua_tonumber(L, 2));
        rootTransform.position.y = static_cast<float>(lua_tonumber(L, 3));
        applyRootTransform = true;
    }
    if (lua_isnumber(L, 4)) {
        rootTransform.rotation = static_cast<float>(lua_tonumber(L, 4));
        applyRootTransform = true;
    }

    shared::EntityId parentId = shared::kInvalidEntityId;
    if (!lua_isnoneornil(L, 5)) {
        if (const auto *parentNode = static_cast<NodeUserdata *>(luaL_testudata(L, 5, kNodeMetatable))) {
            if (parentNode->scene && parentNode->scene->registry().valid(parentNode->entity)) {
                if (const auto *idComp = parentNode->scene->registry().try_get<IdComponent>(parentNode->entity)) {
                    parentId = idComp->id;
                }
            }
        }
    }

    const entt::entity spawned = bridge->self->spawnPrefab(path, rootTransform, applyRootTransform, parentId);
    if (spawned == entt::null) {
        lua_pushnil(L);
        return 1;
    }

    pushNode(L, *bridge->scene, spawned);
    return 1;
}

int sceneDestroy(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *node = static_cast<NodeUserdata *>(luaL_testudata(L, 1, kNodeMetatable));
    if (!bridge || !bridge->self || !node || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (bridge->self->isPendingDestroy(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    bridge->self->queueDestroy(node->entity);
    lua_pushboolean(L, 1);
    return 1;
}

int sceneChange(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const char *path = luaL_checkstring(L, 1);
    if (!bridge || !bridge->self) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const bool stopMusic = lua_isnoneornil(L, 2) ? true : (lua_toboolean(L, 2) != 0);
    lua_pushboolean(L, bridge->self->requestSceneChange(path, stopMusic) ? 1 : 0);
    return 1;
}

int sceneReload(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->self) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const bool stopMusic = lua_isnoneornil(L, 1) ? true : (lua_toboolean(L, 1) != 0);
    lua_pushboolean(L, bridge->self->requestSceneReload(stopMusic) ? 1 : 0);
    return 1;
}

int sceneGetCurrentPath(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene || (*bridge->scene)->sourcePath().empty()) {
        lua_pushnil(L);
        return 1;
    }
    const std::string &path = (*bridge->scene)->sourcePath();
    lua_pushlstring(L, path.data(), path.size());
    return 1;
}

int sceneSetLightingEnabled(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        return 0;
    }
    (*bridge->scene)->setLightingEnabled(lua_toboolean(L, 1) != 0);
    return 0;
}

int sceneIsLightingEnabled(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const bool enabled = (bridge && bridge->scene && *bridge->scene) ? (*bridge->scene)->lightingEnabled() : false;
    lua_pushboolean(L, enabled ? 1 : 0);
    return 1;
}

int sceneSetAmbientColor(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        return 0;
    }
    const float r = static_cast<float>(luaL_checknumber(L, 1));
    const float g = static_cast<float>(luaL_checknumber(L, 2));
    const float b = static_cast<float>(luaL_checknumber(L, 3));
    (*bridge->scene)->setAmbientColor({r, g, b, 1.0f});
    if (!lua_isnoneornil(L, 4)) {
        (*bridge->scene)->setAmbientIntensity(static_cast<float>(luaL_checknumber(L, 4)));
    }
    return 0;
}

int sceneGetAmbientColor(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 4;
    }
    const auto &color = (*bridge->scene)->ambientColor();
    lua_pushnumber(L, color.x);
    lua_pushnumber(L, color.y);
    lua_pushnumber(L, color.z);
    lua_pushnumber(L, (*bridge->scene)->ambientIntensity());
    return 4;
}

int sceneSetLightingQuality(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        return 0;
    }
    const std::string_view quality = luaL_checkstring(L, 1);
    if (quality == "performance") {
        (*bridge->scene)->setLightingQuality(shared::LightingQuality::Performance);
    } else if (quality == "quality") {
        (*bridge->scene)->setLightingQuality(shared::LightingQuality::Quality);
    } else {
        return luaL_argerror(L, 1, "expected 'performance' or 'quality'");
    }
    return 0;
}

int sceneGetLightingQuality(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const bool perf = (bridge && bridge->scene && *bridge->scene && (*bridge->scene)->lightingQuality() == shared::LightingQuality::Performance);
    lua_pushstring(L, perf ? "performance" : "quality");
    return 1;
}

int nodeDestroy(lua_State *L)
{
    return sceneDestroy(L);
}

int nodeIsValid(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *node = static_cast<NodeUserdata *>(luaL_testudata(L, 1, kNodeMetatable));
    if (!node || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const bool pending = (bridge && bridge->self) ? bridge->self->isPendingDestroy(node->entity) : false;
    lua_pushboolean(L, pending ? 0 : 1);
    return 1;
}

int nodeGetParent(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnil(L);
        return 1;
    }
    const auto *hierarchy = node->scene->registry().try_get<HierarchyComponent>(node->entity);
    if (!hierarchy || hierarchy->parent == shared::kInvalidEntityId) {
        lua_pushnil(L);
        return 1;
    }
    const entt::entity parent = node->scene->findEntity(hierarchy->parent);
    if (parent == entt::null || !node->scene->registry().valid(parent)) {
        lua_pushnil(L);
        return 1;
    }
    pushNode(L, node->scene, parent);
    return 1;
}

void pushSignalArg(lua_State *L, RuntimeScene *scene, const SignalArg &arg)
{
    std::visit(
        [L, scene](const auto &value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, std::monostate>) {
                lua_pushnil(L);
            } else if constexpr (std::is_same_v<T, bool>) {
                lua_pushboolean(L, value ? 1 : 0);
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                lua_pushinteger(L, static_cast<lua_Integer>(value));
            } else if constexpr (std::is_same_v<T, double>) {
                lua_pushnumber(L, static_cast<lua_Number>(value));
            } else if constexpr (std::is_same_v<T, shared::Vec2>) {
                lua_createtable(L, 2, 0);
                lua_pushnumber(L, static_cast<lua_Number>(value.x));
                lua_rawseti(L, -2, 1);
                lua_pushnumber(L, static_cast<lua_Number>(value.y));
                lua_rawseti(L, -2, 2);
            } else if constexpr (std::is_same_v<T, shared::Vec4>) {
                lua_createtable(L, 4, 0);
                lua_pushnumber(L, static_cast<lua_Number>(value.x));
                lua_rawseti(L, -2, 1);
                lua_pushnumber(L, static_cast<lua_Number>(value.y));
                lua_rawseti(L, -2, 2);
                lua_pushnumber(L, static_cast<lua_Number>(value.z));
                lua_rawseti(L, -2, 3);
                lua_pushnumber(L, static_cast<lua_Number>(value.w));
                lua_rawseti(L, -2, 4);
            } else if constexpr (std::is_same_v<T, std::string>) {
                lua_pushlstring(L, value.data(), value.size());
            } else if constexpr (std::is_same_v<T, SignalEntityRef>) {
                if (scene) {
                    const entt::entity entity = scene->findEntity(value.id);
                    if (entity != entt::null) {
                        pushNode(L, scene, entity);
                        return;
                    }
                }
                lua_pushnil(L);
            }
        },
        arg);
}

SignalArg readSignalArg(lua_State *L, int index)
{
    const int absIndex = lua_absindex(L, index);
    const int luaType = lua_type(L, absIndex);
    if (luaType == LUA_TNIL || luaType == LUA_TNONE) {
        return std::monostate{};
    }
    if (luaType == LUA_TBOOLEAN) {
        return lua_toboolean(L, absIndex) != 0;
    }
    if (luaType == LUA_TNUMBER) {
        if (lua_isinteger(L, absIndex)) {
            return static_cast<std::int64_t>(lua_tointeger(L, absIndex));
        }
        return static_cast<double>(lua_tonumber(L, absIndex));
    }
    if (luaType == LUA_TSTRING) {
        std::size_t len = 0;
        const char *str = lua_tolstring(L, absIndex, &len);
        return std::string(str, len);
    }
    if (luaType == LUA_TUSERDATA) {
        if (auto *node = static_cast<NodeUserdata *>(luaL_testudata(L, absIndex, kNodeMetatable))) {
            if (node->scene && node->scene->registry().valid(node->entity)) {
                if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
                    return SignalEntityRef{id->id};
                }
            }
        }
        return std::monostate{};
    }
    if (luaType == LUA_TTABLE) {
        float v4[4]{};
        if (readVecFromTable(L, absIndex, 4, v4)) {
            return shared::Vec4{v4[0], v4[1], v4[2], v4[3]};
        }
        float v2[2]{};
        if (readVecFromTable(L, absIndex, 2, v2)) {
            return shared::Vec2{v2[0], v2[1]};
        }
    }
    return std::monostate{};
}

int nodeConnectSignal(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *signalName = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TFUNCTION);

    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->signals || !*bridge->signals || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushinteger(L, static_cast<lua_Integer>(kInvalidSignalConnectionId));
        return 1;
    }

    const auto *emitterId = node->scene->registry().try_get<IdComponent>(node->entity);
    if (!emitterId) {
        lua_pushinteger(L, static_cast<lua_Integer>(kInvalidSignalConnectionId));
        return 1;
    }

    lua_pushvalue(L, 3);
    const int fnRef = luaL_ref(L, LUA_REGISTRYINDEX);
    const std::string signalCopy(signalName);

    const SignalConnectionId id =
        (*bridge->signals)
            ->connect(
                emitterId->id,
                signalCopy,
                [L, bridge, fnRef, signalCopy](std::span<const SignalArg> args) {
                    lua_rawgeti(L, LUA_REGISTRYINDEX, fnRef);
                    if (!lua_isfunction(L, -1)) {
                        lua_pop(L, 1);
                        return;
                    }
                    RuntimeScene *activeScene = (bridge && bridge->scene) ? *bridge->scene : nullptr;
                    for (const auto &arg : args) {
                        pushSignalArg(L, activeScene, arg);
                    }
                    if (lua_pcall(L, static_cast<int>(args.size()), 0, 0) != LUA_OK) {
                        if (bridge && bridge->log && *bridge->log) {
                            const char *err = lua_tostring(L, -1);
                            (*bridge->log)(ScriptLogLevel::Error, "lua error in signal '" + signalCopy + "': " + (err ? err : "(non-string error)"));
                        }
                        lua_pop(L, 1);
                    }
                },
                shared::kInvalidEntityId,
                [L, bridge, fnRef](SignalConnectionId removedId) {
                    if (bridge && bridge->luaConnections) {
                        bridge->luaConnections->erase(removedId);
                    }
                    luaL_unref(L, LUA_REGISTRYINDEX, fnRef);
                });

    if (id == kInvalidSignalConnectionId) {
        luaL_unref(L, LUA_REGISTRYINDEX, fnRef);
    } else if (bridge->luaConnections) {
        bridge->luaConnections->insert(id);
    }

    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int nodeDisconnectSignal(lua_State *L)
{
    (void)checkNode(L, 1);
    const auto id = static_cast<SignalConnectionId>(luaL_checkinteger(L, 2));
    EngineBridge *bridge = getBridge(L);
    const bool removed = (bridge && bridge->signals && *bridge->signals) ? (*bridge->signals)->disconnect(id) : false;
    lua_pushboolean(L, removed ? 1 : 0);
    return 1;
}

int nodeEmitSignal(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *signalName = luaL_checkstring(L, 2);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->signals || !*bridge->signals || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }

    const auto *emitterId = node->scene->registry().try_get<IdComponent>(node->entity);
    if (!emitterId) {
        return 0;
    }

    const int argCount = lua_gettop(L);
    std::vector<SignalArg> args;
    if (argCount >= 3) {
        args.reserve(static_cast<std::size_t>(argCount - 2));
        for (int i = 3; i <= argCount; ++i) {
            args.push_back(readSignalArg(L, i));
        }
    }

    (*bridge->signals)->emitSignal(emitterId->id, signalName, args);
    return 0;
}

const Input *getInput(EngineBridge *bridge)
{
    return (bridge && bridge->input) ? *bridge->input : nullptr;
}

int inputIsKeyDown(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const auto key = static_cast<KeyCode>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, (input && input->isKeyDown(key)) ? 1 : 0);
    return 1;
}

int inputIsKeyPressed(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const auto key = static_cast<KeyCode>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, (input && input->isKeyPressed(key)) ? 1 : 0);
    return 1;
}

int inputGetTextInput(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    if (!input) {
        lua_pushliteral(L, "");
        return 1;
    }
    const std::string &text = input->textInput();
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int inputIsCharPressed(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    std::size_t len = 0;
    const char *ch = luaL_checklstring(L, 1, &len);
    const bool caseSensitive = lua_isnoneornil(L, 2) ? false : (lua_toboolean(L, 2) != 0);
    if (!input || len == 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, input->isCharPressed(ch[0], caseSensitive) ? 1 : 0);
    return 1;
}

int inputIsMouseButtonDown(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const auto button = static_cast<MouseButton>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, (input && input->isMouseButtonDown(button)) ? 1 : 0);
    return 1;
}

int inputIsMouseButtonPressed(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const auto button = static_cast<MouseButton>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, (input && input->isMouseButtonPressed(button)) ? 1 : 0);
    return 1;
}

int inputIsMouseButtonReleased(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const auto button = static_cast<MouseButton>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, (input && input->isMouseButtonReleased(button)) ? 1 : 0);
    return 1;
}

int inputGetMousePosition(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const glm::vec2 pos = input ? input->mousePosition() : glm::vec2{0.0f, 0.0f};
    lua_pushnumber(L, static_cast<lua_Number>(pos.x));
    lua_pushnumber(L, static_cast<lua_Number>(pos.y));
    return 2;
}

int inputGetMouseWorldPosition(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const Input *input = getInput(bridge);
    if (!input || !bridge || !bridge->cameraProvider || !(*bridge->cameraProvider)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const shared::Camera2D cam = (*bridge->cameraProvider)();
    const glm::vec2 screenPos = input->mousePosition();
    const shared::Vec2 worldPos = cam.screenToWorld(shared::Vec2{screenPos.x, screenPos.y});
    lua_pushnumber(L, static_cast<lua_Number>(worldPos.x));
    lua_pushnumber(L, static_cast<lua_Number>(worldPos.y));
    return 2;
}

int inputGetMouseDelta(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const glm::vec2 delta = input ? input->mouseDelta() : glm::vec2{0.0f, 0.0f};
    lua_pushnumber(L, static_cast<lua_Number>(delta.x));
    lua_pushnumber(L, static_cast<lua_Number>(delta.y));
    return 2;
}

int inputGetScrollDelta(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const glm::vec2 scroll = input ? input->scrollDelta() : glm::vec2{0.0f, 0.0f};
    lua_pushnumber(L, static_cast<lua_Number>(scroll.x));
    lua_pushnumber(L, static_cast<lua_Number>(scroll.y));
    return 2;
}

int inputGetGamepadCount(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    lua_pushinteger(L, input ? static_cast<lua_Integer>(input->gamepadCount()) : 0);
    return 1;
}

int inputIsGamepadConnected(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const lua_Integer index = luaL_checkinteger(L, 1);
    const bool connected = input && index >= 0 && input->isGamepadConnected(static_cast<std::size_t>(index));
    lua_pushboolean(L, connected ? 1 : 0);
    return 1;
}

int inputIsGamepadButtonDown(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const lua_Integer index = luaL_checkinteger(L, 1);
    const auto button = static_cast<GamepadButton>(luaL_checkinteger(L, 2));
    const bool down = input && index >= 0 && input->isGamepadButtonDown(static_cast<std::size_t>(index), button);
    lua_pushboolean(L, down ? 1 : 0);
    return 1;
}

int inputIsGamepadButtonPressed(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const lua_Integer index = luaL_checkinteger(L, 1);
    const auto button = static_cast<GamepadButton>(luaL_checkinteger(L, 2));
    const bool pressed = input && index >= 0 && input->isGamepadButtonPressed(static_cast<std::size_t>(index), button);
    lua_pushboolean(L, pressed ? 1 : 0);
    return 1;
}

int inputIsGamepadButtonReleased(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const lua_Integer index = luaL_checkinteger(L, 1);
    const auto button = static_cast<GamepadButton>(luaL_checkinteger(L, 2));
    const bool released = input && index >= 0 && input->isGamepadButtonReleased(static_cast<std::size_t>(index), button);
    lua_pushboolean(L, released ? 1 : 0);
    return 1;
}

int inputGetGamepadAxis(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const lua_Integer index = luaL_checkinteger(L, 1);
    const auto axis = static_cast<GamepadAxis>(luaL_checkinteger(L, 2));
    const float value = (input && index >= 0) ? input->gamepadAxis(static_cast<std::size_t>(index), axis) : 0.0f;
    lua_pushnumber(L, static_cast<lua_Number>(value));
    return 1;
}

void readOptionalBool(lua_State *L, int tableIndex, const char *key, bool &out)
{
    lua_getfield(L, tableIndex, key);
    if (!lua_isnil(L, -1)) {
        out = lua_toboolean(L, -1) != 0;
    }
    lua_pop(L, 1);
}

void readOptionalInt(lua_State *L, int tableIndex, const char *key, int &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<int>(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);
}

void readOptionalUInt32(lua_State *L, int tableIndex, const char *key, std::uint32_t &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<std::uint32_t>(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);
}

void readOptionalEntityId(lua_State *L, int tableIndex, const char *key, shared::EntityId &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<shared::EntityId>(lua_tointeger(L, -1));
    } else if (const auto *node = static_cast<NodeUserdata *>(luaL_testudata(L, -1, kNodeMetatable))) {
        if (node->scene && node->scene->registry().valid(node->entity)) {
            if (const auto *idComp = node->scene->registry().try_get<IdComponent>(node->entity)) {
                out = idComp->id;
            }
        }
    }
    lua_pop(L, 1);
}

void readOptionalFloat(lua_State *L, int tableIndex, const char *key, float &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<float>(lua_tonumber(L, -1));
    }
    lua_pop(L, 1);
}

void readOptionalString(lua_State *L, int tableIndex, const char *key, std::string &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isstring(L, -1)) {
        std::size_t len = 0;
        const char *str = lua_tolstring(L, -1, &len);
        out.assign(str, len);
    }
    lua_pop(L, 1);
}

void readOptionalVec2(lua_State *L, int tableIndex, const char *key, shared::Vec2 &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_istable(L, -1)) {
        const int vecIdx = lua_absindex(L, -1);
        lua_rawgeti(L, vecIdx, 1);
        if (lua_isnumber(L, -1)) {
            out.x = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 2);
        if (lua_isnumber(L, -1)) {
            out.y = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        readOptionalFloat(L, vecIdx, "x", out.x);
        readOptionalFloat(L, vecIdx, "y", out.y);
    }
    lua_pop(L, 1);
}

void readOptionalVec4(lua_State *L, int tableIndex, const char *key, shared::Vec4 &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_istable(L, -1)) {
        const int vecIdx = lua_absindex(L, -1);
        lua_rawgeti(L, vecIdx, 1);
        if (lua_isnumber(L, -1)) {
            out.x = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 2);
        if (lua_isnumber(L, -1)) {
            out.y = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 3);
        if (lua_isnumber(L, -1)) {
            out.z = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 4);
        if (lua_isnumber(L, -1)) {
            out.w = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        readOptionalFloat(L, vecIdx, "r", out.x);
        readOptionalFloat(L, vecIdx, "g", out.y);
        readOptionalFloat(L, vecIdx, "b", out.z);
        readOptionalFloat(L, vecIdx, "a", out.w);
        readOptionalFloat(L, vecIdx, "x", out.x);
        readOptionalFloat(L, vecIdx, "y", out.y);
        readOptionalFloat(L, vecIdx, "z", out.z);
        readOptionalFloat(L, vecIdx, "w", out.w);
    }
    lua_pop(L, 1);
}

shared::SpriteComponent parseSpriteComponent(lua_State *L, int opts)
{
    shared::SpriteComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "texturePath", c.texturePath);
        readOptionalVec4(L, opts, "color", c.color);
        readOptionalVec2(L, opts, "size", c.size);
        readOptionalInt(L, opts, "layer", c.layer);
        readOptionalBool(L, opts, "flipX", c.flipX);
        readOptionalBool(L, opts, "flipY", c.flipY);
        readOptionalBool(L, opts, "visible", c.visible);
        readOptionalString(L, opts, "shaderPath", c.shaderPath);
        readOptionalBool(L, opts, "useAtlas", c.useAtlas);
        shared::Vec4 atlasVec{c.atlasRegion.x, c.atlasRegion.y, c.atlasRegion.width, c.atlasRegion.height};
        readOptionalVec4(L, opts, "atlasRegion", atlasVec);
        c.atlasRegion = {atlasVec.x, atlasVec.y, atlasVec.z, atlasVec.w};
    }
    return c;
}

shared::AnimatedSprite2DComponent parseAnimatedSprite2DComponent(lua_State *L, int opts)
{
    shared::AnimatedSprite2DComponent c;
    if (opts != 0) {
        readOptionalInt(L, opts, "columns", c.columns);
        readOptionalInt(L, opts, "rows", c.rows);
        readOptionalString(L, opts, "defaultClip", c.defaultClip);
        readOptionalBool(L, opts, "autoplay", c.autoplay);
    }
    return c;
}

shared::AnimationPlayerComponent parseAnimationPlayerComponent(lua_State *L, int opts)
{
    shared::AnimationPlayerComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "defaultClip", c.defaultClip);
        readOptionalBool(L, opts, "autoplay", c.autoplay);
    }
    return c;
}

shared::Camera2DComponent parseCamera2DComponent(lua_State *L, int opts)
{
    shared::Camera2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "zoom", c.zoom);
        readOptionalFloat(L, opts, "nearPlane", c.nearPlane);
        readOptionalFloat(L, opts, "farPlane", c.farPlane);
        readOptionalBool(L, opts, "primary", c.primary);
        readOptionalBool(L, opts, "ignoreRotation", c.ignoreRotation);
        readOptionalBool(L, opts, "positionSmoothingEnabled", c.positionSmoothingEnabled);
        readOptionalFloat(L, opts, "positionSmoothingSpeed", c.positionSmoothingSpeed);
        readOptionalVec2(L, opts, "followOffset", c.followOffset);
        readOptionalBool(L, opts, "limitsEnabled", c.limitsEnabled);
        readOptionalFloat(L, opts, "limitLeft", c.limitLeft);
        readOptionalFloat(L, opts, "limitRight", c.limitRight);
        readOptionalFloat(L, opts, "limitBottom", c.limitBottom);
        readOptionalFloat(L, opts, "limitTop", c.limitTop);
        readOptionalFloat(L, opts, "shakeMaxOffset", c.shakeMaxOffset);
        readOptionalFloat(L, opts, "shakeMaxRotation", c.shakeMaxRotation);
        readOptionalFloat(L, opts, "shakeDecay", c.shakeDecay);
        readOptionalEntityId(L, opts, "followTarget", c.followTarget);
    }
    return c;
}

shared::Collider2DComponent parseCollider2DComponent(lua_State *L, int opts)
{
    shared::Collider2DComponent c;
    if (opts != 0) {
        std::string shapeName;
        readOptionalString(L, opts, "shape", shapeName);
        if (shapeName == "circle") {
            c.shape = shared::Collider2DShape::Circle;
        } else if (shapeName == "box") {
            c.shape = shared::Collider2DShape::Box;
        }
        readOptionalVec2(L, opts, "offset", c.offset);
        readOptionalVec2(L, opts, "size", c.size);
        readOptionalFloat(L, opts, "radius", c.radius);
        readOptionalBool(L, opts, "isTrigger", c.isTrigger);
        readOptionalBool(L, opts, "hasDebugColor", c.hasDebugColor);
        readOptionalVec4(L, opts, "debugColor", c.debugColor);
    }
    return c;
}

shared::Area2DComponent parseArea2DComponent(lua_State *L, int opts)
{
    shared::Area2DComponent c;
    if (opts != 0) {
        readOptionalBool(L, opts, "monitoring", c.monitoring);
        readOptionalBool(L, opts, "monitorable", c.monitorable);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::StaticBody2DComponent parseStaticBody2DComponent(lua_State *L, int opts)
{
    shared::StaticBody2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "friction", c.friction);
        readOptionalFloat(L, opts, "restitution", c.restitution);
        readOptionalVec2(L, opts, "constantLinearVelocity", c.constantLinearVelocity);
        readOptionalFloat(L, opts, "constantAngularVelocity", c.constantAngularVelocity);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::AnimatableBody2DComponent parseAnimatableBody2DComponent(lua_State *L, int opts)
{
    shared::AnimatableBody2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "friction", c.friction);
        readOptionalFloat(L, opts, "restitution", c.restitution);
        readOptionalBool(L, opts, "syncToPhysics", c.syncToPhysics);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::CharacterBody2DComponent parseCharacterBody2DComponent(lua_State *L, int opts)
{
    shared::CharacterBody2DComponent c;
    if (opts != 0) {
        std::string mode;
        readOptionalString(L, opts, "motionMode", mode);
        if (mode == "floating") {
            c.motionMode = shared::CharacterBody2DMotionMode::Floating;
        } else if (mode == "grounded") {
            c.motionMode = shared::CharacterBody2DMotionMode::Grounded;
        }
        readOptionalVec2(L, opts, "upDirection", c.upDirection);
        readOptionalFloat(L, opts, "floorMaxAngle", c.floorMaxAngle);
        readOptionalFloat(L, opts, "floorSnapLength", c.floorSnapLength);
        readOptionalBool(L, opts, "floorStopOnSlope", c.floorStopOnSlope);
        readOptionalBool(L, opts, "slideOnCeiling", c.slideOnCeiling);
        readOptionalFloat(L, opts, "wallMinSlideAngle", c.wallMinSlideAngle);
        readOptionalFloat(L, opts, "safeMargin", c.safeMargin);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::RigidBody2DComponent parseRigidBody2DComponent(lua_State *L, int opts)
{
    shared::RigidBody2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "gravityScale", c.gravityScale);
        readOptionalFloat(L, opts, "mass", c.mass);
        readOptionalFloat(L, opts, "linearDamping", c.linearDamping);
        readOptionalFloat(L, opts, "angularDamping", c.angularDamping);
        readOptionalFloat(L, opts, "friction", c.friction);
        readOptionalFloat(L, opts, "restitution", c.restitution);
        readOptionalBool(L, opts, "fixedRotation", c.fixedRotation);
        readOptionalBool(L, opts, "canSleep", c.canSleep);
        readOptionalBool(L, opts, "continuousCollision", c.continuousCollision);
        readOptionalFloat(L, opts, "inertia", c.inertia);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::AudioSourceComponent parseAudioSourceComponent(lua_State *L, int opts)
{
    shared::AudioSourceComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "audioPath", c.audioPath);
        readOptionalFloat(L, opts, "volume", c.volume);
        readOptionalFloat(L, opts, "pitch", c.pitch);
        readOptionalBool(L, opts, "loop", c.loop);
        readOptionalBool(L, opts, "playOnStart", c.playOnStart);
    }
    return c;
}

shared::ScriptComponent parseScriptComponent(lua_State *L, int opts)
{
    shared::ScriptComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "scriptPath", c.scriptPath);
    }
    return c;
}

shared::TilemapComponent parseTilemapComponent(lua_State *L, int opts)
{
    shared::TilemapComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "mapPath", c.mapPath);
        readOptionalFloat(L, opts, "pixelsPerUnit", c.pixelsPerUnit);
        readOptionalInt(L, opts, "baseLayer", c.baseLayer);
        readOptionalBool(L, opts, "generateCollision", c.generateCollision);
        readOptionalBool(L, opts, "visible", c.visible);
        readOptionalVec4(L, opts, "tint", c.tint);
    }
    return c;
}

shared::ParticleEmitter2DComponent parseParticleEmitter2DComponent(lua_State *L, int opts)
{
    shared::ParticleEmitter2DComponent c;
    if (opts != 0) {
        readOptionalBool(L, opts, "emitting", c.emitting);
        readOptionalBool(L, opts, "oneShot", c.oneShot);
        readOptionalBool(L, opts, "localSpace", c.localSpace);
        readOptionalInt(L, opts, "maxParticles", c.maxParticles);
        readOptionalFloat(L, opts, "emissionRate", c.emissionRate);
        readOptionalInt(L, opts, "burstCount", c.burstCount);
        readOptionalFloat(L, opts, "lifetimeMin", c.lifetimeMin);
        readOptionalFloat(L, opts, "lifetimeMax", c.lifetimeMax);
        readOptionalVec2(L, opts, "spawnOffset", c.spawnOffset);
        readOptionalVec2(L, opts, "spawnArea", c.spawnArea);
        readOptionalFloat(L, opts, "directionAngle", c.directionAngle);
        readOptionalFloat(L, opts, "spreadAngle", c.spreadAngle);
        readOptionalFloat(L, opts, "speedMin", c.speedMin);
        readOptionalFloat(L, opts, "speedMax", c.speedMax);
        readOptionalVec2(L, opts, "gravity", c.gravity);
        readOptionalFloat(L, opts, "damping", c.damping);
        readOptionalFloat(L, opts, "rotationMin", c.rotationMin);
        readOptionalFloat(L, opts, "rotationMax", c.rotationMax);
        readOptionalFloat(L, opts, "angularVelocityMin", c.angularVelocityMin);
        readOptionalFloat(L, opts, "angularVelocityMax", c.angularVelocityMax);
        readOptionalFloat(L, opts, "sizeStart", c.sizeStart);
        readOptionalFloat(L, opts, "sizeEnd", c.sizeEnd);
        readOptionalVec4(L, opts, "colorStart", c.colorStart);
        readOptionalVec4(L, opts, "colorEnd", c.colorEnd);
        readOptionalString(L, opts, "texturePath", c.texturePath);
        readOptionalInt(L, opts, "layer", c.layer);
        readOptionalBool(L, opts, "additive", c.additive);
    }
    return c;
}

shared::PointLight2DComponent parsePointLight2DComponent(lua_State *L, int opts)
{
    shared::PointLight2DComponent c;
    if (opts != 0) {
        readOptionalVec4(L, opts, "color", c.color);
        readOptionalFloat(L, opts, "intensity", c.intensity);
        readOptionalFloat(L, opts, "radius", c.radius);
        readOptionalFloat(L, opts, "falloff", c.falloff);
        readOptionalBool(L, opts, "castShadows", c.castShadows);
        readOptionalBool(L, opts, "enabled", c.enabled);
    }
    return c;
}

shared::DirectionalLight2DComponent parseDirectionalLight2DComponent(lua_State *L, int opts)
{
    shared::DirectionalLight2DComponent c;
    if (opts != 0) {
        readOptionalVec4(L, opts, "color", c.color);
        readOptionalFloat(L, opts, "intensity", c.intensity);
        readOptionalBool(L, opts, "enabled", c.enabled);
    }
    return c;
}

shared::LightOccluder2DComponent parseLightOccluder2DComponent(lua_State *L, int opts)
{
    shared::LightOccluder2DComponent c;
    if (opts != 0) {
        std::string shapeName;
        readOptionalString(L, opts, "shape", shapeName);
        if (shapeName == "circle") {
            c.shape = shared::LightOccluder2DShape::Circle;
        } else if (shapeName == "polygon") {
            c.shape = shared::LightOccluder2DShape::Polygon;
        } else if (shapeName == "box") {
            c.shape = shared::LightOccluder2DShape::Box;
        }
        readOptionalVec2(L, opts, "offset", c.offset);
        readOptionalVec2(L, opts, "size", c.size);
        readOptionalFloat(L, opts, "radius", c.radius);
        readOptionalBool(L, opts, "closed", c.closed);
        readOptionalBool(L, opts, "enabled", c.enabled);
        lua_getfield(L, opts, "polygon");
        if (lua_istable(L, -1)) {
            const int polyIdx = lua_absindex(L, -1);
            const lua_Integer count = static_cast<lua_Integer>(lua_rawlen(L, polyIdx));
            c.polygon.reserve(static_cast<std::size_t>(count));
            for (lua_Integer i = 1; i <= count; ++i) {
                lua_rawgeti(L, polyIdx, i);
                if (lua_istable(L, -1)) {
                    const int ptIdx = lua_absindex(L, -1);
                    shared::Vec2 pt{0.0f, 0.0f};
                    lua_rawgeti(L, ptIdx, 1);
                    if (lua_isnumber(L, -1)) {
                        pt.x = static_cast<float>(lua_tonumber(L, -1));
                    }
                    lua_pop(L, 1);
                    lua_rawgeti(L, ptIdx, 2);
                    if (lua_isnumber(L, -1)) {
                        pt.y = static_cast<float>(lua_tonumber(L, -1));
                    }
                    lua_pop(L, 1);
                    c.polygon.push_back(pt);
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
    }
    return c;
}

bool parseComponentFromLua(lua_State *L, std::string_view typeName, int optsIndex, shared::ComponentData &out)
{
    if (typeName == "sprite") {
        out = parseSpriteComponent(L, optsIndex);
        return true;
    }
    if (typeName == "animated_sprite2d") {
        out = parseAnimatedSprite2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "animation_player") {
        out = parseAnimationPlayerComponent(L, optsIndex);
        return true;
    }
    if (typeName == "camera2d") {
        out = parseCamera2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "collider2d") {
        out = parseCollider2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "area2d") {
        out = parseArea2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "static_body2d") {
        out = parseStaticBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "animatable_body2d") {
        out = parseAnimatableBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "character_body2d") {
        out = parseCharacterBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "rigid_body2d") {
        out = parseRigidBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "audio_source") {
        out = parseAudioSourceComponent(L, optsIndex);
        return true;
    }
    if (typeName == "script") {
        out = parseScriptComponent(L, optsIndex);
        return true;
    }
    if (typeName == "tilemap") {
        out = parseTilemapComponent(L, optsIndex);
        return true;
    }
    if (typeName == "particle_emitter2d") {
        out = parseParticleEmitter2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "point_light2d") {
        out = parsePointLight2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "directional_light2d") {
        out = parseDirectionalLight2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "light_occluder2d") {
        out = parseLightOccluder2DComponent(L, optsIndex);
        return true;
    }
    return false;
}

int sceneCreateNode(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->self || !bridge->scene || !*bridge->scene) {
        lua_pushnil(L);
        return 1;
    }

    const std::string name = lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
    shared::Transform transform{};
    if (lua_isnumber(L, 2)) {
        transform.position.x = static_cast<float>(lua_tonumber(L, 2));
    }
    if (lua_isnumber(L, 3)) {
        transform.position.y = static_cast<float>(lua_tonumber(L, 3));
    }
    if (lua_isnumber(L, 4)) {
        transform.rotation = static_cast<float>(lua_tonumber(L, 4));
    }

    shared::EntityId parentId = shared::kInvalidEntityId;
    if (!lua_isnoneornil(L, 5)) {
        if (const auto *parentNode = static_cast<NodeUserdata *>(luaL_testudata(L, 5, kNodeMetatable))) {
            if (parentNode->scene && parentNode->scene->registry().valid(parentNode->entity)) {
                if (const auto *idComp = parentNode->scene->registry().try_get<IdComponent>(parentNode->entity)) {
                    parentId = idComp->id;
                }
            }
        }
    }

    const entt::entity entity = bridge->self->createNode(name, transform, parentId);
    if (entity == entt::null) {
        lua_pushnil(L);
        return 1;
    }
    pushNode(L, *bridge->scene, entity);
    return 1;
}

int nodeAddComponent(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *node = static_cast<NodeUserdata *>(luaL_checkudata(L, 1, kNodeMetatable));
    const char *typeName = luaL_checkstring(L, 2);
    int optsIndex = 0;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        optsIndex = 3;
    }

    if (!bridge || !bridge->self || !node || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }

    shared::ComponentData data;
    if (!parseComponentFromLua(L, typeName, optsIndex, data)) {
        if (bridge->log && *bridge->log) {
            (*bridge->log)(ScriptLogLevel::Error, std::string("unknown component type '") + typeName + "' (expected snake_case name)");
        }
        lua_pushboolean(L, 0);
        return 1;
    }

    lua_pushboolean(L, bridge->self->addComponent(node->entity, data) ? 1 : 0);
    return 1;
}

int nodeRemoveComponent(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *node = static_cast<NodeUserdata *>(luaL_checkudata(L, 1, kNodeMetatable));
    const char *typeName = luaL_checkstring(L, 2);
    if (!bridge || !bridge->self || !node || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, bridge->self->removeComponent(node->entity, typeName) ? 1 : 0);
    return 1;
}

int nodeHasComponent(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *node = static_cast<NodeUserdata *>(luaL_checkudata(L, 1, kNodeMetatable));
    const char *typeName = luaL_checkstring(L, 2);
    if (!bridge || !bridge->self || !node || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, bridge->self->hasComponent(node->entity, typeName) ? 1 : 0);
    return 1;
}

const luaL_Reg kNodeMethods[] = {
    {"getId", nodeGetId},
    {"getName", nodeGetName},
    {"getPosition", nodeGetPosition},
    {"getWorldPosition", nodeGetWorldPosition},
    {"setPosition", nodeSetPosition},
    {"getRotation", nodeGetRotation},
    {"setRotation", nodeSetRotation},
    {"getScale", nodeGetScale},
    {"setScale", nodeSetScale},
    {"setColor", nodeSetColor},
    {"getColor", nodeGetColor},
    {"setVisible", nodeSetVisible},
    {"isVisible", nodeIsVisible},
    {"setFlipX", nodeSetFlipX},
    {"getFlipX", nodeGetFlipX},
    {"setFlipY", nodeSetFlipY},
    {"getFlipY", nodeGetFlipY},
    {"setSpriteSize", nodeSetSpriteSize},
    {"getSpriteSize", nodeGetSpriteSize},
    {"setSpriteLayer", nodeSetSpriteLayer},
    {"getSpriteLayer", nodeGetSpriteLayer},
    {"setTexture", nodeSetTexture},
    {"getTexture", nodeGetTexture},
    {"setTilemapTint", nodeSetTilemapTint},
    {"getTilemapTint", nodeGetTilemapTint},
    {"setTilemapBaseLayer", nodeSetTilemapBaseLayer},
    {"getTilemapBaseLayer", nodeGetTilemapBaseLayer},
    {"getShader", nodeGetShader},
    {"setShader", nodeSetShader},
    {"getShaderParam", nodeGetShaderParam},
    {"setShaderParam", nodeSetShaderParam},
    {"clearShaderParams", nodeClearShaderParams},
    {"setAtlasRegion", nodeSetAtlasRegion},
    {"getAtlasRegion", nodeGetAtlasRegion},
    {"clearAtlasRegion", nodeClearAtlasRegion},
    {"playAnimation", nodePlayAnimation},
    {"stopAnimation", nodeStopAnimation},
    {"pauseAnimation", nodePauseAnimation},
    {"setAnimationFrame", nodeSetAnimationFrame},
    {"getAnimation", nodeGetAnimation},
    {"isAnimationPlaying", nodeIsAnimationPlaying},
    {"startParticles", nodeStartParticles},
    {"stopParticles", nodeStopParticles},
    {"restartParticles", nodeRestartParticles},
    {"emitBurst", nodeEmitBurst},
    {"clearParticles", nodeClearParticles},
    {"isParticlesEmitting", nodeIsParticlesEmitting},
    {"getParticleCount", nodeGetParticleCount},
    {"setLightEnabled", nodeSetLightEnabled},
    {"isLightEnabled", nodeIsLightEnabled},
    {"setLightColor", nodeSetLightColor},
    {"setLightIntensity", nodeSetLightIntensity},
    {"setLightRadius", nodeSetLightRadius},
    {"setLightCastShadows", nodeSetLightCastShadows},
    {"getLightColor", nodeGetLightColor},
    {"getLightIntensity", nodeGetLightIntensity},
    {"getLightRadius", nodeGetLightRadius},
    {"setLightFalloff", nodeSetLightFalloff},
    {"getLightFalloff", nodeGetLightFalloff},
    {"getLightCastShadows", nodeGetLightCastShadows},
    {"setOccluderEnabled", nodeSetOccluderEnabled},
    {"isOccluderEnabled", nodeIsOccluderEnabled},
    {"setCameraZoom", nodeSetCameraZoom},
    {"getCameraZoom", nodeGetCameraZoom},
    {"setCameraIgnoreRotation", nodeSetCameraIgnoreRotation},
    {"isCameraIgnoreRotation", nodeIsCameraIgnoreRotation},
    {"setCameraPrimary", nodeSetCameraPrimary},
    {"isCameraPrimary", nodeIsCameraPrimary},
    {"setCameraFollowTarget", nodeSetCameraFollowTarget},
    {"snapCameraToTarget", nodeSnapCameraToTarget},
    {"setCameraSmoothing", nodeSetCameraSmoothing},
    {"setCameraFollowOffset", nodeSetCameraFollowOffset},
    {"setCameraLimits", nodeSetCameraLimits},
    {"addCameraTrauma", nodeAddCameraTrauma},
    {"shakeCamera", nodeShakeCamera},
    {"stopCameraShake", nodeStopCameraShake},
    {"playPropertyAnimation", nodePlayPropertyAnimation},
    {"pausePropertyAnimation", nodePausePropertyAnimation},
    {"stopPropertyAnimation", nodeStopPropertyAnimation},
    {"seekPropertyAnimation", nodeSeekPropertyAnimation},
    {"getPropertyAnimation", nodeGetPropertyAnimation},
    {"isPropertyAnimationPlaying", nodeIsPropertyAnimationPlaying},
    {"setPropertyAnimationSpeedScale", nodeSetPropertyAnimationSpeedScale},
    {"getPropertyAnimationSpeedScale", nodeGetPropertyAnimationSpeedScale},
    {"getVelocity", nodeGetVelocity},
    {"setVelocity", nodeSetVelocity},
    {"getAngularVelocity", nodeGetAngularVelocity},
    {"setAngularVelocity", nodeSetAngularVelocity},
    {"applyForce", nodeApplyForce},
    {"applyImpulse", nodeApplyImpulse},
    {"applyTorque", nodeApplyTorque},
    {"moveAndSlide", nodeMoveAndSlide},
    {"isGrounded", nodeIsGrounded},
    {"connect", nodeConnectSignal},
    {"disconnect", nodeDisconnectSignal},
    {"emit", nodeEmitSignal},
    {"destroy", nodeDestroy},
    {"isValid", nodeIsValid},
    {"getParent", nodeGetParent},
    {"addComponent", nodeAddComponent},
    {"removeComponent", nodeRemoveComponent},
    {"hasComponent", nodeHasComponent},
    {nullptr, nullptr},
};

const luaL_Reg kSceneFunctions[] = {
    {"findNode", sceneFindNode},
    {"findNodeByName", sceneFindNodeByName},
    {"createNode", sceneCreateNode},
    {"spawn", sceneSpawn},
    {"destroy", sceneDestroy},
    {"change", sceneChange},
    {"reload", sceneReload},
    {"getCurrentPath", sceneGetCurrentPath},
    {"setLightingEnabled", sceneSetLightingEnabled},
    {"isLightingEnabled", sceneIsLightingEnabled},
    {"setAmbientColor", sceneSetAmbientColor},
    {"getAmbientColor", sceneGetAmbientColor},
    {"setLightingQuality", sceneSetLightingQuality},
    {"getLightingQuality", sceneGetLightingQuality},
    {nullptr, nullptr},
};

const luaL_Reg kInputFunctions[] = {
    {"isKeyDown", inputIsKeyDown},
    {"isKeyPressed", inputIsKeyPressed},
    {"getTextInput", inputGetTextInput},
    {"isCharPressed", inputIsCharPressed},
    {"isMouseButtonDown", inputIsMouseButtonDown},
    {"isMouseButtonPressed", inputIsMouseButtonPressed},
    {"isMouseButtonReleased", inputIsMouseButtonReleased},
    {"getMousePosition", inputGetMousePosition},
    {"getMouseWorldPosition", inputGetMouseWorldPosition},
    {"getMouseDelta", inputGetMouseDelta},
    {"getScrollDelta", inputGetScrollDelta},
    {"getGamepadCount", inputGetGamepadCount},
    {"isGamepadConnected", inputIsGamepadConnected},
    {"isGamepadButtonDown", inputIsGamepadButtonDown},
    {"isGamepadButtonPressed", inputIsGamepadButtonPressed},
    {"isGamepadButtonReleased", inputIsGamepadButtonReleased},
    {"getGamepadAxis", inputGetGamepadAxis},
    {nullptr, nullptr},
};

const luaL_Reg kPhysicsFunctions[] = {
    {"raycast", physicsRaycast},
    {"getGravity", physicsGetGravity},
    {"setGravity", physicsSetGravity},
    {nullptr, nullptr},
};

} // namespace

ScriptEngine::ScriptEngine() = default;

ScriptEngine::~ScriptEngine()
{
    shutdown();
}

bool ScriptEngine::init()
{
    if (m_lua) {
        return true;
    }

    m_lua = luaL_newstate();
    if (!m_lua) {
        return false;
    }

    luaL_openlibs(m_lua);

    auto *bridge = static_cast<EngineBridge *>(lua_newuserdata(m_lua, sizeof(EngineBridge)));
    bridge->self = this;
    bridge->scene = &m_scene;
    bridge->input = &m_input;
    bridge->physics = &m_physics;
    bridge->signals = &m_signals;
    bridge->tweens = &m_tweens;
    bridge->ui = &m_ui;
    bridge->audio = &m_audio;
    bridge->resources = &m_resources;
    bridge->luaConnections = &m_luaSignalConnections;
    bridge->luaTweenRefs = &m_luaTweenRefs;
    bridge->luaUiEventRefs = &m_luaUiEventRefs;
    bridge->log = &m_logCallback;
    bridge->cameraProvider = &m_cameraProvider;
    lua_setfield(m_lua, LUA_REGISTRYINDEX, kEngineRegistryKey);

    luaL_newmetatable(m_lua, kNodeMetatable);
    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kNodeMethods, 0);
    lua_setfield(m_lua, -2, "__index");
    lua_pop(m_lua, 1);

    luaL_newmetatable(m_lua, kTweenMetatable);
    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kTweenMethods, 0);
    lua_setfield(m_lua, -2, "__index");
    lua_pop(m_lua, 1);

    lua_register(m_lua, "log", luaLog);
    lua_register(m_lua, "print", luaLog);

    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kSceneFunctions, 0);
    lua_setglobal(m_lua, "scene");

    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kInputFunctions, 0);
    lua_setglobal(m_lua, "input");

    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kPhysicsFunctions, 0);
    lua_setglobal(m_lua, "physics");

    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kTweenFunctions, 0);
    lua_setglobal(m_lua, "tween");

    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kUiFunctions, 0);
    lua_setglobal(m_lua, "ui");

    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kAudioFunctions, 0);
    lua_setglobal(m_lua, "audio");

    lua_newtable(m_lua);
    const auto bindEase = [this](const char *name, EaseType ease) {
        lua_pushinteger(m_lua, static_cast<lua_Integer>(ease));
        lua_setfield(m_lua, -2, name);
    };
    bindEase("Linear", EaseType::Linear);
    bindEase("QuadIn", EaseType::QuadIn);
    bindEase("QuadOut", EaseType::QuadOut);
    bindEase("QuadInOut", EaseType::QuadInOut);
    bindEase("CubicIn", EaseType::CubicIn);
    bindEase("CubicOut", EaseType::CubicOut);
    bindEase("CubicInOut", EaseType::CubicInOut);
    bindEase("SineIn", EaseType::SineIn);
    bindEase("SineOut", EaseType::SineOut);
    bindEase("SineInOut", EaseType::SineInOut);
    bindEase("ExpoIn", EaseType::ExpoIn);
    bindEase("ExpoOut", EaseType::ExpoOut);
    bindEase("ExpoInOut", EaseType::ExpoInOut);
    bindEase("BackIn", EaseType::BackIn);
    bindEase("BackOut", EaseType::BackOut);
    bindEase("BackInOut", EaseType::BackInOut);
    bindEase("BounceOut", EaseType::BounceOut);
    lua_setglobal(m_lua, "Ease");

    lua_newtable(m_lua);
    const auto bindKey = [this](const char *name, KeyCode code) {
        lua_pushinteger(m_lua, static_cast<lua_Integer>(code));
        lua_setfield(m_lua, -2, name);
    };
    bindKey("A", KeyCode::A);
    bindKey("B", KeyCode::B);
    bindKey("C", KeyCode::C);
    bindKey("D", KeyCode::D);
    bindKey("E", KeyCode::E);
    bindKey("F", KeyCode::F);
    bindKey("G", KeyCode::G);
    bindKey("H", KeyCode::H);
    bindKey("I", KeyCode::I);
    bindKey("J", KeyCode::J);
    bindKey("K", KeyCode::K);
    bindKey("L", KeyCode::L);
    bindKey("M", KeyCode::M);
    bindKey("N", KeyCode::N);
    bindKey("O", KeyCode::O);
    bindKey("P", KeyCode::P);
    bindKey("Q", KeyCode::Q);
    bindKey("R", KeyCode::R);
    bindKey("S", KeyCode::S);
    bindKey("T", KeyCode::T);
    bindKey("U", KeyCode::U);
    bindKey("V", KeyCode::V);
    bindKey("W", KeyCode::W);
    bindKey("X", KeyCode::X);
    bindKey("Y", KeyCode::Y);
    bindKey("Z", KeyCode::Z);
    bindKey("Num0", KeyCode::Num0);
    bindKey("Num1", KeyCode::Num1);
    bindKey("Num2", KeyCode::Num2);
    bindKey("Num3", KeyCode::Num3);
    bindKey("Num4", KeyCode::Num4);
    bindKey("Num5", KeyCode::Num5);
    bindKey("Num6", KeyCode::Num6);
    bindKey("Num7", KeyCode::Num7);
    bindKey("Num8", KeyCode::Num8);
    bindKey("Num9", KeyCode::Num9);
    bindKey("Escape", KeyCode::Escape);
    bindKey("Enter", KeyCode::Enter);
    bindKey("Space", KeyCode::Space);
    bindKey("Tab", KeyCode::Tab);
    bindKey("Backspace", KeyCode::Backspace);
    bindKey("Delete", KeyCode::Delete);
    bindKey("Up", KeyCode::Up);
    bindKey("Down", KeyCode::Down);
    bindKey("Left", KeyCode::Left);
    bindKey("Right", KeyCode::Right);
    bindKey("LShift", KeyCode::LShift);
    bindKey("RShift", KeyCode::RShift);
    bindKey("LCtrl", KeyCode::LCtrl);
    bindKey("RCtrl", KeyCode::RCtrl);
    bindKey("LAlt", KeyCode::LAlt);
    bindKey("RAlt", KeyCode::RAlt);
    bindKey("F1", KeyCode::F1);
    bindKey("F2", KeyCode::F2);
    bindKey("F3", KeyCode::F3);
    bindKey("F4", KeyCode::F4);
    bindKey("F5", KeyCode::F5);
    bindKey("F6", KeyCode::F6);
    bindKey("F7", KeyCode::F7);
    bindKey("F8", KeyCode::F8);
    bindKey("F9", KeyCode::F9);
    bindKey("F10", KeyCode::F10);
    bindKey("F11", KeyCode::F11);
    bindKey("F12", KeyCode::F12);
    lua_setglobal(m_lua, "Key");

    lua_newtable(m_lua);
    const auto bindMouseButton = [this](const char *name, MouseButton button) {
        lua_pushinteger(m_lua, static_cast<lua_Integer>(button));
        lua_setfield(m_lua, -2, name);
    };
    bindMouseButton("Left", MouseButton::Left);
    bindMouseButton("Middle", MouseButton::Middle);
    bindMouseButton("Right", MouseButton::Right);
    bindMouseButton("X1", MouseButton::X1);
    bindMouseButton("X2", MouseButton::X2);
    lua_setglobal(m_lua, "MouseButton");

    lua_newtable(m_lua);
    const auto bindGamepadButton = [this](const char *name, GamepadButton button) {
        lua_pushinteger(m_lua, static_cast<lua_Integer>(button));
        lua_setfield(m_lua, -2, name);
    };
    bindGamepadButton("South", GamepadButton::South);
    bindGamepadButton("East", GamepadButton::East);
    bindGamepadButton("West", GamepadButton::West);
    bindGamepadButton("North", GamepadButton::North);
    bindGamepadButton("Back", GamepadButton::Back);
    bindGamepadButton("Guide", GamepadButton::Guide);
    bindGamepadButton("Start", GamepadButton::Start);
    bindGamepadButton("LeftStick", GamepadButton::LeftStick);
    bindGamepadButton("RightStick", GamepadButton::RightStick);
    bindGamepadButton("LeftShoulder", GamepadButton::LeftShoulder);
    bindGamepadButton("RightShoulder", GamepadButton::RightShoulder);
    bindGamepadButton("DPadUp", GamepadButton::DPadUp);
    bindGamepadButton("DPadDown", GamepadButton::DPadDown);
    bindGamepadButton("DPadLeft", GamepadButton::DPadLeft);
    bindGamepadButton("DPadRight", GamepadButton::DPadRight);
    lua_setglobal(m_lua, "GamepadButton");

    lua_newtable(m_lua);
    const auto bindGamepadAxis = [this](const char *name, GamepadAxis axis) {
        lua_pushinteger(m_lua, static_cast<lua_Integer>(axis));
        lua_setfield(m_lua, -2, name);
    };
    bindGamepadAxis("LeftX", GamepadAxis::LeftX);
    bindGamepadAxis("LeftY", GamepadAxis::LeftY);
    bindGamepadAxis("RightX", GamepadAxis::RightX);
    bindGamepadAxis("RightY", GamepadAxis::RightY);
    bindGamepadAxis("LeftTrigger", GamepadAxis::LeftTrigger);
    bindGamepadAxis("RightTrigger", GamepadAxis::RightTrigger);
    lua_setglobal(m_lua, "GamepadAxis");

    return true;
}

void ScriptEngine::shutdown()
{
    if (!m_lua) {
        return;
    }
    clearScene();
    lua_close(m_lua);
    m_lua = nullptr;
    m_scene = nullptr;
}

void ScriptEngine::setLogCallback(LogCallback callback)
{
    m_logCallback = std::move(callback);
}

void ScriptEngine::setInput(const Input *input)
{
    m_input = input;
}

void ScriptEngine::setCameraProvider(CameraProvider provider)
{
    m_cameraProvider = std::move(provider);
}

void ScriptEngine::setPhysics(PhysicsWorld2D *physics)
{
    m_physics = physics;
}

void ScriptEngine::setSignalDispatcher(SignalDispatcher *dispatcher)
{
    if (m_signals == dispatcher) {
        return;
    }
    disconnectLuaSignals();
    m_signals = dispatcher;
}

void ScriptEngine::setTweenManager(TweenManager *tweens)
{
    m_tweens = tweens;
}

void ScriptEngine::setUiContext(UiContext *ui)
{
    if (m_ui == ui) {
        return;
    }
    releaseLuaUiListeners();
    m_ui = ui;
}

void ScriptEngine::setAudioEngine(AudioEngine *audio)
{
    m_audio = audio;
}

void ScriptEngine::setResourceManager(ResourceManager *resources)
{
    m_resources = resources;
}

void ScriptEngine::releaseLuaUiListeners()
{
    std::unordered_map<std::uint64_t, int> pending;
    pending.swap(m_luaUiEventRefs);
    for (const auto &[subId, ref] : pending) {
        if (m_ui) {
            m_ui->unsubscribeEvent(subId);
        }
        if (m_lua) {
            luaL_unref(m_lua, LUA_REGISTRYINDEX, ref);
        }
    }
}

void ScriptEngine::releaseLuaTweenCallbacks()
{
    if (!m_lua) {
        m_luaTweenRefs.clear();
        return;
    }
    for (const int ref : m_luaTweenRefs) {
        luaL_unref(m_lua, LUA_REGISTRYINDEX, ref);
    }
    m_luaTweenRefs.clear();
}

void ScriptEngine::disconnectLuaSignals()
{
    if (!m_signals) {
        m_luaSignalConnections.clear();
        return;
    }
    std::unordered_set<std::uint64_t> pending;
    pending.swap(m_luaSignalConnections);
    for (const SignalConnectionId id : pending) {
        m_signals->disconnect(id);
    }
}

void ScriptEngine::setBasePath(std::string basePath)
{
    m_basePath = std::move(basePath);
}

void ScriptEngine::bindScene(RuntimeScene &scene)
{
    clearScene();
    m_scene = &scene;

    if (!m_lua) {
        return;
    }

    auto view = scene.registry().view<ScriptComponent>();
    for (const entt::entity entity : view) {
        const auto &script = view.get<ScriptComponent>(entity);
        if (script.scriptPath.empty()) {
            continue;
        }

        std::filesystem::path resolvedPath(script.scriptPath);
        if (resolvedPath.is_relative() && !m_basePath.empty()) {
            resolvedPath = std::filesystem::path(m_basePath) / resolvedPath;
        }

        const int envRef = createEntityEnvironment(scene, entity, &script.properties);

        int loadStatus = LUA_OK;
        if (m_resources && m_resources->isPacked()) {
            std::string source;
            std::string readError;
            if (!m_resources->readAssetText(script.scriptPath, source, &readError)) {
                logMessage(ScriptLogLevel::Error, "lua load error (" + script.scriptPath + "): " + readError);
                luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
                continue;
            }
            const std::string chunkName = "@" + script.scriptPath;
            loadStatus = luaL_loadbufferx(m_lua, source.data(), source.size(), chunkName.c_str(), "t");
        } else {
            loadStatus = luaL_loadfile(m_lua, resolvedPath.string().c_str());
        }
        if (loadStatus != LUA_OK) {
            logMessage(ScriptLogLevel::Error, "lua load error (" + script.scriptPath + "): " + lua_tostring(m_lua, -1));
            lua_pop(m_lua, 1);
            luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
            continue;
        }

        if (!createInstanceFromResult(scene, entity, envRef, false)) {
            luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
        }
    }

    bindSignalConnections(scene);

    std::vector<entt::entity> readyEntities;
    readyEntities.reserve(m_instances.size());
    for (const auto &[entity, instance] : m_instances) {
        (void)instance;
        readyEntities.push_back(entity);
    }
    for (const entt::entity entity : readyEntities) {
        const auto it = m_instances.find(entity);
        if (it == m_instances.end()) {
            continue;
        }
        it->second.readyCalled = callLifecycle(it->second, "onReady", 0);
    }
    flushPendingDestroys();
    flushPendingSceneChange();
}

std::string ScriptEngine::resolvePrefabPath(const std::string &path) const
{
    if (path.empty()) {
        return {};
    }
    if (m_resources != nullptr) {
        return m_resources->resolveAssetPath(path);
    }
    std::filesystem::path resolvedPath(path);
    if (resolvedPath.is_relative() && !m_basePath.empty()) {
        resolvedPath = std::filesystem::path(m_basePath) / resolvedPath;
    }
    return resolvedPath.lexically_normal().string();
}

void ScriptEngine::bindSignalConnections(RuntimeScene &scene)
{
    if (!m_lua || !m_signals) {
        return;
    }

    std::vector<entt::entity> entities;
    const auto view = scene.registry().view<IdComponent, SignalConnectionsComponent>();
    for (const entt::entity emitterEntity : view) {
        entities.push_back(emitterEntity);
    }
    bindSignalConnectionsForEntities(scene, entities);
}

void ScriptEngine::bindSignalConnectionsForEntities(RuntimeScene &scene, std::span<const entt::entity> entities)
{
    if (!m_lua || !m_signals) {
        return;
    }

    auto &registry = scene.registry();
    for (const entt::entity emitterEntity : entities) {
        if (emitterEntity == entt::null || !registry.valid(emitterEntity)) {
            continue;
        }
        const auto *emitterId = registry.try_get<IdComponent>(emitterEntity);
        const auto *connComp = registry.try_get<SignalConnectionsComponent>(emitterEntity);
        if (!emitterId || !connComp) {
            continue;
        }

        for (const auto &conn : connComp->connections) {
            if (conn.signal.empty() || conn.target == shared::kInvalidEntityId || conn.method.empty()) {
                continue;
            }
            const entt::entity targetEntity = scene.findEntity(conn.target);
            if (targetEntity == entt::null) {
                continue;
            }
            const auto instanceIt = m_instances.find(targetEntity);
            if (instanceIt == m_instances.end()) {
                continue;
            }

            const int envRef = instanceIt->second.envRef;
            const std::string method = conn.method;
            const std::string signalName = conn.signal;
            const bool oneShot = conn.oneShot;
            auto connIdPtr = std::make_shared<SignalConnectionId>(kInvalidSignalConnectionId);

            const SignalConnectionId id = m_signals->connect(
                emitterId->id,
                signalName,
                [this, envRef, method, signalName, oneShot, connIdPtr](std::span<const SignalArg> args) {
                    if (!m_lua) {
                        return;
                    }
                    if (oneShot && m_signals && *connIdPtr != kInvalidSignalConnectionId) {
                        m_signals->disconnect(*connIdPtr);
                    }
                    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, envRef);
                    if (!lua_istable(m_lua, -1)) {
                        lua_pop(m_lua, 1);
                        return;
                    }
                    lua_getfield(m_lua, -1, method.c_str());
                    if (!lua_isfunction(m_lua, -1)) {
                        lua_pop(m_lua, 2);
                        return;
                    }
                    for (const auto &arg : args) {
                        pushSignalArg(m_lua, m_scene, arg);
                    }
                    if (lua_pcall(m_lua, static_cast<int>(args.size()), 0, 0) != LUA_OK) {
                        logMessage(ScriptLogLevel::Error, "lua error in signal '" + signalName + "' -> " + method + ": " + lua_tostring(m_lua, -1));
                        lua_pop(m_lua, 2);
                        return;
                    }
                    lua_pop(m_lua, 1);
                },
                conn.target,
                [this](SignalConnectionId removedId) {
                    m_luaSignalConnections.erase(removedId);
                });
            *connIdPtr = id;
            if (id != kInvalidSignalConnectionId) {
                m_luaSignalConnections.insert(id);
            }
        }
    }
}

void ScriptEngine::bindSpawnedEntities(RuntimeScene &scene, std::span<const entt::entity> entities)
{
    auto &registry = scene.registry();

    if (m_physics != nullptr) {
        std::vector<shared::EntityId> entityIds;
        entityIds.reserve(entities.size());
        for (const entt::entity entity : entities) {
            if (const auto *idComp = registry.try_get<IdComponent>(entity)) {
                entityIds.push_back(idComp->id);
            }
        }
        m_physics->syncEntitiesFromScene(scene, entityIds, m_resources);
    }

    for (const entt::entity entity : entities) {
        if (const auto *anim = registry.try_get<AnimatedSprite2DComponent>(entity)) {
            if (anim->autoplay && !anim->defaultClip.empty()) {
                playSpriteAnimation(scene, entity, anim->defaultClip, true);
            }
        }
    }

    std::vector<entt::entity> newScriptEntities;
    if (m_lua) {
        for (const entt::entity entity : entities) {
            const auto *script = registry.try_get<ScriptComponent>(entity);
            if (!script || script->scriptPath.empty()) {
                continue;
            }

            std::filesystem::path resolvedPath(script->scriptPath);
            if (resolvedPath.is_relative() && !m_basePath.empty()) {
                resolvedPath = std::filesystem::path(m_basePath) / resolvedPath;
            }

            const int envRef = createEntityEnvironment(scene, entity, &script->properties);
            int loadStatus = LUA_OK;
            if (m_resources && m_resources->isPacked()) {
                std::string source;
                std::string readError;
                if (!m_resources->readAssetText(script->scriptPath, source, &readError)) {
                    logMessage(ScriptLogLevel::Error, "lua load error (" + script->scriptPath + "): " + readError);
                    luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
                    continue;
                }
                const std::string chunkName = "@" + script->scriptPath;
                loadStatus = luaL_loadbufferx(m_lua, source.data(), source.size(), chunkName.c_str(), "t");
            } else {
                loadStatus = luaL_loadfile(m_lua, resolvedPath.string().c_str());
            }
            if (loadStatus != LUA_OK) {
                logMessage(ScriptLogLevel::Error, "lua load error (" + script->scriptPath + "): " + lua_tostring(m_lua, -1));
                lua_pop(m_lua, 1);
                luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
                continue;
            }

            if (!createInstanceFromResult(scene, entity, envRef, false)) {
                luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
                continue;
            }
            newScriptEntities.push_back(entity);
        }
    }

    bindSignalConnectionsForEntities(scene, entities);

    for (const entt::entity entity : entities) {
        if (const auto *player = registry.try_get<AnimationPlayerComponent>(entity)) {
            if (player->autoplay && !player->defaultClip.empty()) {
                playPropertyAnimation(scene, entity, player->defaultClip, true, this);
            }
        }
    }

    if (m_audio && m_audio->isInitialized()) {
        for (const entt::entity entity : entities) {
            const auto *source = registry.try_get<AudioSourceComponent>(entity);
            if (!source || !source->playOnStart || source->audioPath.empty()) {
                continue;
            }
            if (m_resources && m_resources->isPacked()) {
                playSourceFromResources(m_audio, m_resources, source->audioPath, source->volume, source->pitch, source->loop);
            } else {
                const std::string resolvedAudio = resolvePrefabPath(source->audioPath);
                m_audio->playSource(resolvedAudio, source->volume, source->pitch, source->loop);
            }
        }
    }

    for (const entt::entity entity : newScriptEntities) {
        const auto it = m_instances.find(entity);
        if (it == m_instances.end()) {
            continue;
        }
        it->second.readyCalled = callLifecycle(it->second, "onReady", 0);
    }
}

entt::entity ScriptEngine::spawnPrefab(const std::string &path, const shared::Transform &rootTransform, bool applyRootTransform, shared::EntityId parentId)
{
    if (!m_scene) {
        logMessage(ScriptLogLevel::Error, "cannot spawn prefab '" + path + "': no active scene");
        return entt::null;
    }

    std::string error;
    SpawnResult spawned;
    if (m_resources && m_resources->isPacked()) {
        spawned = m_scene->instantiatePrefabFromSource(path, *m_resources, rootTransform, applyRootTransform, parentId, &error);
    } else {
        const std::string resolvedPath = resolvePrefabPath(path);
        spawned = m_scene->instantiatePrefabFromFile(resolvedPath, rootTransform, applyRootTransform, parentId, &error);
    }
    if (spawned.root == entt::null) {
        logMessage(ScriptLogLevel::Error, "failed to spawn prefab '" + path + "': " + (error.empty() ? "empty or invalid scene" : error));
        return entt::null;
    }

    bindSpawnedEntities(*m_scene, spawned.entities);
    return spawned.root;
}

void ScriptEngine::detachScript(entt::entity entity)
{
    const auto instIt = m_instances.find(entity);
    if (instIt == m_instances.end()) {
        return;
    }
    const ScriptInstance instance = instIt->second;
    m_instances.erase(instIt);
    if (m_lua) {
        callLifecycle(instance, "onDestroy", 0);
        luaL_unref(m_lua, LUA_REGISTRYINDEX, instance.envRef);
    }
}

void ScriptEngine::syncEntityPhysics(entt::entity entity, bool useParentOwner)
{
    if (!m_physics || !m_scene || !m_scene->registry().valid(entity)) {
        return;
    }

    const auto &registry = m_scene->registry();
    entt::entity owner = entity;
    if (useParentOwner) {
        if (const auto *hierarchy = registry.try_get<HierarchyComponent>(entity)) {
            if (hierarchy->parent != shared::kInvalidEntityId) {
                const entt::entity parent = m_scene->findEntity(hierarchy->parent);
                if (parent != entt::null && registry.valid(parent)) {
                    owner = parent;
                }
            }
        }
    }

    const auto *ownerIdComp = registry.try_get<IdComponent>(owner);
    if (!ownerIdComp) {
        return;
    }

    // pass the owner body together with all direct child colliders so recreating the body preserves sibling shapes
    std::vector<shared::EntityId> ids;
    ids.push_back(ownerIdComp->id);

    const auto colliderView = registry.view<IdComponent, HierarchyComponent, Collider2DComponent>();
    for (const entt::entity child : colliderView) {
        if (child == owner) {
            continue;
        }
        if (colliderView.get<HierarchyComponent>(child).parent != ownerIdComp->id) {
            continue;
        }
        if (registry.any_of<Area2DComponent, CharacterBody2DComponent, StaticBody2DComponent, AnimatableBody2DComponent, RigidBody2DComponent>(child)) {
            continue;
        }
        ids.push_back(colliderView.get<IdComponent>(child).id);
    }

    m_physics->syncEntitiesFromScene(*m_scene, ids, m_resources);
}

bool ScriptEngine::loadAndBindScript(RuntimeScene &scene, entt::entity entity, const ScriptComponent &script)
{
    if (!m_lua || script.scriptPath.empty()) {
        return false;
    }

    std::filesystem::path resolvedPath(script.scriptPath);
    if (resolvedPath.is_relative() && !m_basePath.empty()) {
        resolvedPath = std::filesystem::path(m_basePath) / resolvedPath;
    }

    const int envRef = createEntityEnvironment(scene, entity, &script.properties);
    int loadStatus = LUA_OK;
    if (m_resources && m_resources->isPacked()) {
        std::string source;
        std::string readError;
        if (!m_resources->readAssetText(script.scriptPath, source, &readError)) {
            logMessage(ScriptLogLevel::Error, "lua load error (" + script.scriptPath + "): " + readError);
            luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
            return false;
        }
        const std::string chunkName = "@" + script.scriptPath;
        loadStatus = luaL_loadbufferx(m_lua, source.data(), source.size(), chunkName.c_str(), "t");
    } else {
        loadStatus = luaL_loadfile(m_lua, resolvedPath.string().c_str());
    }
    if (loadStatus != LUA_OK) {
        logMessage(ScriptLogLevel::Error, "lua load error (" + script.scriptPath + "): " + lua_tostring(m_lua, -1));
        lua_pop(m_lua, 1);
        luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
        return false;
    }

    if (!createInstanceFromResult(scene, entity, envRef, true)) {
        luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
        return false;
    }
    return true;
}

entt::entity ScriptEngine::createNode(const std::string &name, const shared::Transform &transform, shared::EntityId parentId)
{
    if (!m_scene) {
        logMessage(ScriptLogLevel::Error, "cannot create node: no active scene");
        return entt::null;
    }
    return m_scene->createEntity(name, transform, parentId);
}

namespace
{
template<typename... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

bool hasPhysicsBodyComponent(const entt::registry &registry, entt::entity entity)
{
    return registry.any_of<Area2DComponent, CharacterBody2DComponent, StaticBody2DComponent, AnimatableBody2DComponent, RigidBody2DComponent>(entity);
}
} // namespace

bool ScriptEngine::addComponent(entt::entity entity, const shared::ComponentData &component)
{
    if (!m_scene) {
        logMessage(ScriptLogLevel::Error, "cannot add component: no active scene");
        return false;
    }
    if (entity == entt::null || !m_scene->registry().valid(entity)) {
        return false;
    }
    if (std::holds_alternative<shared::SceneInstanceComponent>(component)) {
        return false;
    }

    if (std::holds_alternative<shared::ScriptComponent>(component)) {
        detachScript(entity);
    }

    if (!m_scene->addComponentFromData(entity, component)) {
        return false;
    }

    auto &registry = m_scene->registry();
    std::visit(Overloaded{
                   [this, entity, &registry](const shared::Collider2DComponent &) {
                       syncEntityPhysics(entity, !hasPhysicsBodyComponent(registry, entity));
                   },
                   [this, entity](const shared::Area2DComponent &) {
                       syncEntityPhysics(entity, false);
                   },
                   [this, entity](const shared::StaticBody2DComponent &) {
                       syncEntityPhysics(entity, false);
                   },
                   [this, entity](const shared::AnimatableBody2DComponent &) {
                       syncEntityPhysics(entity, false);
                   },
                   [this, entity](const shared::CharacterBody2DComponent &) {
                       syncEntityPhysics(entity, false);
                   },
                   [this, entity](const shared::RigidBody2DComponent &) {
                       syncEntityPhysics(entity, false);
                   },
                   [this, entity](const shared::TilemapComponent &) {
                       syncEntityPhysics(entity, false);
                   },
                   [this, entity, &registry](const shared::AnimatedSprite2DComponent &) {
                       if (const auto *anim = registry.try_get<AnimatedSprite2DComponent>(entity)) {
                           if (anim->autoplay && !anim->defaultClip.empty()) {
                               playSpriteAnimation(*m_scene, entity, anim->defaultClip, true);
                           }
                       }
                   },
                   [this, entity, &registry](const shared::AnimationPlayerComponent &) {
                       if (const auto *player = registry.try_get<AnimationPlayerComponent>(entity)) {
                           if (player->autoplay && !player->defaultClip.empty()) {
                               playPropertyAnimation(*m_scene, entity, player->defaultClip, true, this);
                           }
                       }
                   },
                   [this, entity, &registry](const shared::AudioSourceComponent &) {
                       if (m_audio && m_audio->isInitialized()) {
                           if (const auto *source = registry.try_get<AudioSourceComponent>(entity)) {
                               if (source->playOnStart && !source->audioPath.empty()) {
                                   if (m_resources && m_resources->isPacked()) {
                                       playSourceFromResources(m_audio, m_resources, source->audioPath, source->volume, source->pitch, source->loop);
                                   } else {
                                       const std::string resolvedAudio = resolvePrefabPath(source->audioPath);
                                       m_audio->playSource(resolvedAudio, source->volume, source->pitch, source->loop);
                                   }
                               }
                           }
                       }
                   },
                   [this, entity](const shared::Camera2DComponent &) {
                       initializeCamera(*m_scene, entity);
                   },
                   [this, entity, &registry](const shared::ScriptComponent &) {
                       if (const auto *script = registry.try_get<ScriptComponent>(entity)) {
                           loadAndBindScript(*m_scene, entity, *script);
                       }
                   },
                   [](const shared::SpriteComponent &) { },
                   [](const shared::ParticleEmitter2DComponent &) { },
                   [](const shared::PointLight2DComponent &) { },
                   [](const shared::DirectionalLight2DComponent &) { },
                   [](const shared::LightOccluder2DComponent &) { },
                   [](const shared::SceneInstanceComponent &) { },
               },
               component);

    return true;
}

bool ScriptEngine::removeComponent(entt::entity entity, std::string_view typeName)
{
    if (!m_scene || entity == entt::null || !m_scene->registry().valid(entity)) {
        return false;
    }

    auto &registry = m_scene->registry();
    const auto resyncOrDestroyOwnBody = [this, &registry, entity]() {
        if (!m_physics) {
            return;
        }
        if (hasPhysicsBodyComponent(registry, entity) || registry.all_of<TilemapComponent>(entity)) {
            syncEntityPhysics(entity, false);
            return;
        }
        if (const auto *idComp = registry.try_get<IdComponent>(entity)) {
            m_physics->destroyBodyForEntity(idComp->id);
        }
    };

    if (typeName == "sprite") {
        return m_scene->removeComponent<SpriteComponent>(entity);
    }
    if (typeName == "animated_sprite2d") {
        return m_scene->removeComponent<AnimatedSprite2DComponent>(entity);
    }
    if (typeName == "animation_player") {
        return m_scene->removeComponent<AnimationPlayerComponent>(entity);
    }
    if (typeName == "camera2d") {
        return m_scene->removeComponent<Camera2DComponent>(entity);
    }
    if (typeName == "collider2d") {
        const bool removed = m_scene->removeComponent<Collider2DComponent>(entity);
        if (removed) {
            syncEntityPhysics(entity, !hasPhysicsBodyComponent(registry, entity));
        }
        return removed;
    }
    if (typeName == "area2d") {
        const bool removed = m_scene->removeComponent<Area2DComponent>(entity);
        if (removed) {
            resyncOrDestroyOwnBody();
        }
        return removed;
    }
    if (typeName == "static_body2d") {
        const bool removed = m_scene->removeComponent<StaticBody2DComponent>(entity);
        if (removed) {
            resyncOrDestroyOwnBody();
        }
        return removed;
    }
    if (typeName == "animatable_body2d") {
        const bool removed = m_scene->removeComponent<AnimatableBody2DComponent>(entity);
        if (removed) {
            resyncOrDestroyOwnBody();
        }
        return removed;
    }
    if (typeName == "character_body2d") {
        const bool removed = m_scene->removeComponent<CharacterBody2DComponent>(entity);
        if (removed) {
            resyncOrDestroyOwnBody();
        }
        return removed;
    }
    if (typeName == "rigid_body2d") {
        const bool removed = m_scene->removeComponent<RigidBody2DComponent>(entity);
        if (removed) {
            resyncOrDestroyOwnBody();
        }
        return removed;
    }
    if (typeName == "audio_source") {
        return m_scene->removeComponent<AudioSourceComponent>(entity);
    }
    if (typeName == "script") {
        const bool hadComponent = m_scene->hasComponent<ScriptComponent>(entity);
        const bool hadInstance = m_instances.contains(entity);
        if (!hadComponent && !hadInstance) {
            return false;
        }
        detachScript(entity);
        return m_scene->removeComponent<ScriptComponent>(entity) || hadInstance;
    }
    if (typeName == "tilemap") {
        const bool removed = m_scene->removeComponent<TilemapComponent>(entity);
        if (removed) {
            resyncOrDestroyOwnBody();
        }
        return removed;
    }
    if (typeName == "particle_emitter2d") {
        return m_scene->removeComponent<ParticleEmitter2DComponent>(entity);
    }
    if (typeName == "point_light2d") {
        return m_scene->removeComponent<PointLight2DComponent>(entity);
    }
    if (typeName == "directional_light2d") {
        return m_scene->removeComponent<DirectionalLight2DComponent>(entity);
    }
    if (typeName == "light_occluder2d") {
        return m_scene->removeComponent<LightOccluder2DComponent>(entity);
    }

    logMessage(ScriptLogLevel::Error, std::string("unknown component type '") + std::string(typeName) + "' (expected snake_case name)");
    return false;
}

bool ScriptEngine::hasComponent(entt::entity entity, std::string_view typeName) const
{
    if (!m_scene || entity == entt::null || !m_scene->registry().valid(entity)) {
        return false;
    }

    if (typeName == "sprite") {
        return m_scene->hasComponent<SpriteComponent>(entity);
    }
    if (typeName == "animated_sprite2d") {
        return m_scene->hasComponent<AnimatedSprite2DComponent>(entity);
    }
    if (typeName == "animation_player") {
        return m_scene->hasComponent<AnimationPlayerComponent>(entity);
    }
    if (typeName == "camera2d") {
        return m_scene->hasComponent<Camera2DComponent>(entity);
    }
    if (typeName == "collider2d") {
        return m_scene->hasComponent<Collider2DComponent>(entity);
    }
    if (typeName == "area2d") {
        return m_scene->hasComponent<Area2DComponent>(entity);
    }
    if (typeName == "static_body2d") {
        return m_scene->hasComponent<StaticBody2DComponent>(entity);
    }
    if (typeName == "animatable_body2d") {
        return m_scene->hasComponent<AnimatableBody2DComponent>(entity);
    }
    if (typeName == "character_body2d") {
        return m_scene->hasComponent<CharacterBody2DComponent>(entity);
    }
    if (typeName == "rigid_body2d") {
        return m_scene->hasComponent<RigidBody2DComponent>(entity);
    }
    if (typeName == "audio_source") {
        return m_scene->hasComponent<AudioSourceComponent>(entity);
    }
    if (typeName == "script") {
        return m_scene->hasComponent<ScriptComponent>(entity);
    }
    if (typeName == "tilemap") {
        return m_scene->hasComponent<TilemapComponent>(entity);
    }
    if (typeName == "particle_emitter2d") {
        return m_scene->hasComponent<ParticleEmitter2DComponent>(entity);
    }
    if (typeName == "point_light2d") {
        return m_scene->hasComponent<PointLight2DComponent>(entity);
    }
    if (typeName == "directional_light2d") {
        return m_scene->hasComponent<DirectionalLight2DComponent>(entity);
    }
    if (typeName == "light_occluder2d") {
        return m_scene->hasComponent<LightOccluder2DComponent>(entity);
    }
    return false;
}

void ScriptEngine::queueDestroy(entt::entity entity)
{
    if (!m_scene || entity == entt::null || !m_scene->registry().valid(entity)) {
        return;
    }
    if (m_pendingDestroySet.insert(entity).second) {
        m_pendingDestroys.push_back(entity);
    }
}

bool ScriptEngine::isPendingDestroy(entt::entity entity) const
{
    return m_pendingDestroySet.contains(entity);
}

void ScriptEngine::flushPendingDestroys()
{
    if (m_pendingDestroys.empty()) {
        return;
    }
    if (!m_scene) {
        m_pendingDestroys.clear();
        m_pendingDestroySet.clear();
        return;
    }

    // swap out before invoking onDestroy so callbacks can safely queue more destroys
    std::vector<entt::entity> roots;
    roots.swap(m_pendingDestroys);
    m_pendingDestroySet.clear();

    std::vector<entt::entity> toDestroy;
    std::unordered_set<entt::entity> seen;
    for (const entt::entity root : roots) {
        if (!m_scene->registry().valid(root)) {
            continue;
        }
        const std::vector<entt::entity> subtree = m_scene->collectSubtree(root);
        for (const entt::entity entity : subtree) {
            if (seen.insert(entity).second) {
                toDestroy.push_back(entity);
            }
        }
    }

    if (toDestroy.empty()) {
        return;
    }

    for (const entt::entity entity : toDestroy) {
        const auto instIt = m_instances.find(entity);
        if (instIt != m_instances.end()) {
            const ScriptInstance instance = instIt->second;
            m_instances.erase(instIt);
            if (m_lua) {
                callLifecycle(instance, "onDestroy", 0);
                luaL_unref(m_lua, LUA_REGISTRYINDEX, instance.envRef);
            }
        }

        if (const auto *idComp = m_scene->registry().try_get<IdComponent>(entity)) {
            if (m_signals) {
                m_signals->disconnectAllForEntity(idComp->id);
            }
            if (m_physics) {
                m_physics->destroyBodyForEntity(idComp->id);
            }
        }
    }

    m_scene->destroyEntities(toDestroy);
    m_scene->updateWorldTransforms();

    if (!m_pendingDestroys.empty()) {
        flushPendingDestroys();
    }
}

void ScriptEngine::setSceneChangeHandler(SceneChangeHandler handler)
{
    m_sceneChangeHandler = std::move(handler);
}

bool ScriptEngine::requestSceneChange(const std::string &path, bool stopMusic)
{
    if (!m_scene) {
        logMessage(ScriptLogLevel::Error, "cannot change scene to '" + path + "': no active scene");
        return false;
    }
    if (path.empty()) {
        logMessage(ScriptLogLevel::Error, "cannot change scene: empty path");
        return false;
    }

    const std::string resolvedPath = resolvePrefabPath(path);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(resolvedPath, ec) || ec) {
        logMessage(ScriptLogLevel::Error, "cannot change scene to '" + path + "': file not found");
        return false;
    }

    m_pendingScenePath = resolvedPath;
    m_pendingSceneStopMusic = stopMusic;
    return true;
}

bool ScriptEngine::requestSceneReload(bool stopMusic)
{
    if (!m_scene) {
        logMessage(ScriptLogLevel::Error, "cannot reload scene: no active scene");
        return false;
    }
    if (m_scene->sourcePath().empty()) {
        logMessage(ScriptLogLevel::Error, "cannot reload scene: current scene has no source file path");
        return false;
    }
    return requestSceneChange(m_scene->sourcePath(), stopMusic);
}

void ScriptEngine::flushPendingSceneChange()
{
    if (m_pendingScenePath.empty()) {
        return;
    }

    constexpr int kMaxSceneChangeDepth = 8;
    if (m_sceneChangeDepth >= kMaxSceneChangeDepth) {
        logMessage(ScriptLogLevel::Error, "scene change recursion limit exceeded; dropping pending change to '" + m_pendingScenePath + "'");
        m_pendingScenePath.clear();
        m_pendingSceneStopMusic = true;
        return;
    }

    if (!m_scene) {
        m_pendingScenePath.clear();
        m_pendingSceneStopMusic = true;
        return;
    }

    // swap out before switching so onReady/onDestroy callbacks can safely queue another transition
    std::string targetPath;
    targetPath.swap(m_pendingScenePath);
    const bool stopMusic = m_pendingSceneStopMusic;
    m_pendingSceneStopMusic = true;

    struct DepthGuard {
        int &depth;
        explicit DepthGuard(int &d)
            : depth(d)
        {
            ++depth;
        }
        ~DepthGuard()
        {
            --depth;
        }
    } guard(m_sceneChangeDepth);

    std::string error;
    if (m_sceneChangeHandler) {
        if (!m_sceneChangeHandler(targetPath, stopMusic, &error)) {
            logMessage(ScriptLogLevel::Error, "failed to change scene to '" + targetPath + "': " + (error.empty() ? "load failed" : error));
        }
        return;
    }

    shared::Scene resolved;
    if (!RuntimeScene::loadResolvedFromFile(targetPath, resolved, &error)) {
        logMessage(ScriptLogLevel::Error, "failed to change scene to '" + targetPath + "': " + (error.empty() ? "invalid scene" : error));
        return;
    }

    RuntimeScene *targetScene = m_scene;
    clearScene();
    targetScene->instantiate(resolved, targetPath);
    bindScene(*targetScene);
}

void ScriptEngine::clearScene()
{
    m_pendingDestroys.clear();
    m_pendingDestroySet.clear();
    m_pendingScenePath.clear();
    m_pendingSceneStopMusic = true;
    disconnectLuaSignals();
    releaseLuaTweenCallbacks();
    releaseLuaUiListeners();
    if (m_lua) {
        for (const auto &[entity, instance] : m_instances) {
            (void)entity;
            callLifecycle(instance, "onDestroy", 0);
            luaL_unref(m_lua, LUA_REGISTRYINDEX, instance.envRef);
        }
    }
    m_instances.clear();
    m_scene = nullptr;
}

bool ScriptEngine::loadScriptString(RuntimeScene &scene, entt::entity entity, const std::string &source, const std::string &chunkName)
{
    if (!m_lua) {
        return false;
    }
    m_scene = &scene;

    if (const auto it = m_instances.find(entity); it != m_instances.end()) {
        callLifecycle(it->second, "onDestroy", 0);
        luaL_unref(m_lua, LUA_REGISTRYINDEX, it->second.envRef);
        m_instances.erase(it);
    }

    const auto *existingScript = scene.registry().try_get<ScriptComponent>(entity);
    const int envRef = createEntityEnvironment(scene, entity, existingScript ? &existingScript->properties : nullptr);

    if (luaL_loadbuffer(m_lua, source.data(), source.size(), chunkName.c_str()) != LUA_OK) {
        logMessage(ScriptLogLevel::Error, "lua compile error (" + chunkName + "): " + lua_tostring(m_lua, -1));
        lua_pop(m_lua, 1);
        luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
        return false;
    }

    if (!createInstanceFromResult(scene, entity, envRef)) {
        luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
        return false;
    }
    return true;
}

bool ScriptEngine::setEntityProperty(entt::entity entity, std::string_view name, const shared::OverrideValue &value)
{
    if (!m_lua || name.empty()) {
        return false;
    }
    const auto it = m_instances.find(entity);
    if (it == m_instances.end()) {
        return false;
    }

    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, it->second.envRef);
    if (!lua_istable(m_lua, -1)) {
        lua_pop(m_lua, 1);
        return false;
    }
    lua_getfield(m_lua, -1, "props");
    if (!lua_istable(m_lua, -1)) {
        lua_pop(m_lua, 1);
        lua_newtable(m_lua);
        lua_pushvalue(m_lua, -1);
        lua_setfield(m_lua, -3, "props");
    }

    const std::string key(name);
    pushOverrideValue(m_lua, value);
    lua_setfield(m_lua, -2, key.c_str());
    lua_pop(m_lua, 2);
    return true;
}

void ScriptEngine::update(double deltaTime)
{
    if (!m_lua) {
        return;
    }
    std::vector<entt::entity> entities;
    entities.reserve(m_instances.size());
    for (const auto &[entity, instance] : m_instances) {
        (void)instance;
        entities.push_back(entity);
    }
    for (const entt::entity entity : entities) {
        if (m_pendingDestroySet.contains(entity)) {
            continue;
        }
        const auto it = m_instances.find(entity);
        if (it == m_instances.end()) {
            continue;
        }
        callLifecycle(it->second, "onUpdate", 1, deltaTime);
    }
    flushPendingDestroys();
    flushPendingSceneChange();
}

void ScriptEngine::fixedUpdate(double fixedDeltaTime)
{
    if (!m_lua) {
        return;
    }
    std::vector<entt::entity> entities;
    entities.reserve(m_instances.size());
    for (const auto &[entity, instance] : m_instances) {
        (void)instance;
        entities.push_back(entity);
    }
    for (const entt::entity entity : entities) {
        if (m_pendingDestroySet.contains(entity)) {
            continue;
        }
        const auto it = m_instances.find(entity);
        if (it == m_instances.end()) {
            continue;
        }
        callLifecycle(it->second, "onFixedUpdate", 1, fixedDeltaTime);
    }
    flushPendingDestroys();
    flushPendingSceneChange();
}

void ScriptEngine::logMessage(ScriptLogLevel level, const std::string &message) const
{
    if (m_logCallback) {
        m_logCallback(level, message);
    }
}

int ScriptEngine::createEntityEnvironment(RuntimeScene &scene, entt::entity entity, const std::vector<shared::ScriptProperty> *overrides)
{
    lua_newtable(m_lua);
    lua_newtable(m_lua);
    lua_pushglobaltable(m_lua);
    lua_setfield(m_lua, -2, "__index");
    lua_setmetatable(m_lua, -2);

    pushNode(m_lua, &scene, entity);
    lua_setfield(m_lua, -2, "node");

    installExportsHelper(m_lua, lua_absindex(m_lua, -1));

    lua_newtable(m_lua);
    if (overrides != nullptr) {
        for (const auto &prop : *overrides) {
            pushOverrideValue(m_lua, prop.value);
            lua_setfield(m_lua, -2, prop.name.c_str());
        }
    }
    lua_setfield(m_lua, -2, "props");

    return luaL_ref(m_lua, LUA_REGISTRYINDEX);
}

bool ScriptEngine::callLifecycle(const ScriptInstance &instance, const char *functionName, int argCount, double argValue)
{
    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, instance.envRef);
    lua_getfield(m_lua, -1, functionName);
    if (!lua_isfunction(m_lua, -1)) {
        lua_pop(m_lua, 2);
        return true;
    }

    if (argCount == 1) {
        lua_pushnumber(m_lua, argValue);
    }

    if (lua_pcall(m_lua, argCount, 0, 0) != LUA_OK) {
        logMessage(ScriptLogLevel::Error, std::string("lua error in ") + functionName + ": " + lua_tostring(m_lua, -1));
        lua_pop(m_lua, 2);
        return false;
    }

    lua_pop(m_lua, 1);
    return true;
}

bool ScriptEngine::createInstanceFromResult(RuntimeScene &scene, entt::entity entity, int envRef, bool invokeReady)
{
    (void)scene;
    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, envRef);
    lua_setupvalue(m_lua, -2, 1);

    if (lua_pcall(m_lua, 0, 0, 0) != LUA_OK) {
        logMessage(ScriptLogLevel::Error, std::string("lua runtime error: ") + lua_tostring(m_lua, -1));
        lua_pop(m_lua, 1);
        return false;
    }

    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, envRef);
    mergeExportDefaultsIntoProps(m_lua, -1);
    lua_pop(m_lua, 1);

    ScriptInstance instance;
    instance.entity = entity;
    instance.envRef = envRef;
    auto [it, inserted] = m_instances.emplace(entity, instance);
    (void)inserted;
    if (invokeReady) {
        it->second.readyCalled = callLifecycle(it->second, "onReady", 0);
    }
    return true;
}

ScriptExportsResult extractScriptExports(const std::string &source, const std::string &chunkName)
{
    ScriptExportsResult result;
    lua_State *L = luaL_newstate();
    if (!L) {
        result.error = "failed to create Lua inspection state";
        return result;
    }

    openRestrictedLibs(L);
    lua_sethook(L, exportInspectHook, LUA_MASKCOUNT, kMaxExportInspectInstructions);

    // provide an empty sandboxed environment so top-level declarations stay isolated
    lua_newtable(L);
    lua_newtable(L);
    lua_pushglobaltable(L);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    const int envIdx = lua_absindex(L, -1);
    installExportsHelper(L, envIdx);

    if (luaL_loadbuffer(L, source.data(), source.size(), chunkName.c_str()) != LUA_OK) {
        result.error = lua_tostring(L, -1);
        lua_close(L);
        return result;
    }

    lua_pushvalue(L, envIdx);
    lua_setupvalue(L, -2, 1);

    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        result.error = lua_tostring(L, -1);
        lua_close(L);
        return result;
    }

    lua_getfield(L, envIdx, "exports");
    if (lua_isnil(L, -1) || lua_iscfunction(L, -1)) {
        lua_close(L);
        result.ok = true;
        return result;
    }
    if (!lua_istable(L, -1)) {
        result.error = "'exports' must be a table";
        lua_close(L);
        return result;
    }

    const int exportsIdx = lua_absindex(L, -1);
    lua_pushnil(L);
    while (lua_next(L, exportsIdx) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING) {
            lua_pop(L, 1);
            continue;
        }
        const std::string key = lua_tostring(L, -2);
        ScriptExportDescriptor desc;
        if (isDescriptorTable(L, -1)) {
            std::string parseError;
            if (!parseDescriptorTable(L, -1, key, desc, parseError)) {
                result.error = std::move(parseError);
                lua_close(L);
                return result;
            }
        } else {
            desc.name = key;
            if (!inferTypeAndValue(L, -1, desc.type, desc.defaultValue)) {
                result.error = "unsupported export value type for '" + key + "'";
                lua_close(L);
                return result;
            }
        }
        result.exports.push_back(std::move(desc));
        lua_pop(L, 1);
    }

    lua_close(L);

    std::sort(result.exports.begin(), result.exports.end(), [](const ScriptExportDescriptor &a, const ScriptExportDescriptor &b) {
        if (a.hasOrder != b.hasOrder) {
            return a.hasOrder;
        }
        if (a.hasOrder && a.order != b.order) {
            return a.order < b.order;
        }
        return a.name < b.name;
    });

    result.ok = true;
    return result;
}

ScriptExportsResult extractScriptExportsFromFile(const std::string &path)
{
    std::ifstream in(path);
    if (!in.is_open()) {
        ScriptExportsResult result;
        result.error = "failed to open script file: " + path;
        return result;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return extractScriptExports(buffer.str(), path);
}

} // namespace kaira::runtime
