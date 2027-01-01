// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "script_bindings_internal.hpp"

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/tween.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <variant>

namespace kaira::runtime::detail
{

namespace
{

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

} // namespace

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

const luaL_Reg kTweenFunctions[] = {
    {"create", luaTweenCreate},
    {nullptr, nullptr},
};

} // namespace kaira::runtime::detail
