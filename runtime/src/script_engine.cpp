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
#include "script_bindings_internal.hpp"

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

using detail::checkEntity;
using detail::EngineBridge;
using detail::entityConnectSignal;
using detail::entityDestroy;
using detail::entityDisconnectSignal;
using detail::entityEmitSignal;
using detail::entityFindByPath;
using detail::entityFindChild;
using detail::entityGetChildren;
using detail::entityGetParent;
using detail::entityIsDescendantOf;
using detail::entityIsEnabled;
using detail::entityIsEnabledInHierarchy;
using detail::entityIsValid;
using detail::entityIsVisibleInHierarchy;
using detail::entitySetEnabled;
using detail::entitySetParent;
using detail::EntityUserdata;
using detail::getBridge;
using detail::kAudioFunctions;
using detail::kEngineRegistryKey;
using detail::kEntityMetatable;
using detail::kEntityMethods;
using detail::kInputFunctions;
using detail::kTweenFunctions;
using detail::kTweenMetatable;
using detail::kTweenMethods;
using detail::kUiFunctions;
using detail::playSourceFromResources;
using detail::pushEntity;
using detail::pushSignalArg;
using detail::readVecFromTable;
using detail::resolveLuaAssetPath;
using detail::sceneCreateEntity;
using detail::TweenUserdata;

namespace detail
{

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

EngineBridge *getBridge(lua_State *L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, kEngineRegistryKey);
    auto *bridge = static_cast<EngineBridge *>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return bridge;
}

EntityUserdata *checkEntity(lua_State *L, int index)
{
    return static_cast<EntityUserdata *>(luaL_checkudata(L, index, kEntityMetatable));
}

void pushEntity(lua_State *L, RuntimeScene *scene, entt::entity entity)
{
    auto *ud = static_cast<EntityUserdata *>(lua_newuserdata(L, sizeof(EntityUserdata)));
    ud->scene = scene;
    ud->entity = entity;
    luaL_getmetatable(L, kEntityMetatable);
    lua_setmetatable(L, -2);
}

} // namespace detail

namespace
{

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

int sceneFindEntity(lua_State *L)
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
    pushEntity(L, *bridge->scene, entity);
    return 1;
}

int sceneFindEntityByName(lua_State *L)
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
            pushEntity(L, *bridge->scene, entity);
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

    shared::Transform2D rootTransform{};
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
        if (const auto *parentEnt = static_cast<EntityUserdata *>(luaL_testudata(L, 5, kEntityMetatable))) {
            if (parentEnt->scene && parentEnt->scene->registry().valid(parentEnt->entity)) {
                if (const auto *idComp = parentEnt->scene->registry().try_get<IdComponent>(parentEnt->entity)) {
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

    pushEntity(L, *bridge->scene, spawned);
    return 1;
}

int sceneDestroy(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *ent = static_cast<EntityUserdata *>(luaL_testudata(L, 1, kEntityMetatable));
    if (!bridge || !bridge->self || !ent || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (bridge->self->isPendingDestroy(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    bridge->self->queueDestroy(ent->entity);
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
    return 0;
}

int sceneGetAmbientColor(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 3;
    }
    const auto &color = (*bridge->scene)->ambientColor();
    lua_pushnumber(L, color.x);
    lua_pushnumber(L, color.y);
    lua_pushnumber(L, color.z);
    return 3;
}

int sceneSetAmbientIntensity(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        return 0;
    }
    (*bridge->scene)->setAmbientIntensity(static_cast<float>(luaL_checknumber(L, 1)));
    return 0;
}

int sceneGetAmbientIntensity(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->scene || !*bridge->scene) {
        lua_pushnumber(L, 0.0);
        return 1;
    }
    lua_pushnumber(L, (*bridge->scene)->ambientIntensity());
    return 1;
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

} // namespace

namespace detail
{

int entityDestroy(lua_State *L)
{
    return sceneDestroy(L);
}

int entityIsValid(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *ent = static_cast<EntityUserdata *>(luaL_testudata(L, 1, kEntityMetatable));
    if (!ent || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const bool pending = (bridge && bridge->self) ? bridge->self->isPendingDestroy(ent->entity) : false;
    lua_pushboolean(L, pending ? 0 : 1);
    return 1;
}

int entityGetParent(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnil(L);
        return 1;
    }
    const entt::entity parent = ent->scene->getParent(ent->entity);
    if (parent == entt::null) {
        lua_pushnil(L);
        return 1;
    }
    pushEntity(L, ent->scene, parent);
    return 1;
}

int entitySetParent(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }

    shared::EntityId newParentId = shared::kInvalidEntityId;
    if (!lua_isnoneornil(L, 2)) {
        const auto *parent = checkEntity(L, 2);
        if (!parent->scene || parent->scene != ent->scene || !parent->scene->registry().valid(parent->entity)) {
            lua_pushboolean(L, 0);
            return 1;
        }
        const auto *parentId = parent->scene->registry().try_get<IdComponent>(parent->entity);
        if (!parentId || parentId->id == shared::kInvalidEntityId) {
            lua_pushboolean(L, 0);
            return 1;
        }
        newParentId = parentId->id;
    }

    const bool keepWorld = !lua_isnoneornil(L, 3) && lua_toboolean(L, 3) != 0;
    const bool ok = ent->scene->setParent(ent->entity, newParentId, keepWorld);
    if (ok) {
        EngineBridge *bridge = getBridge(L);
        if (bridge && bridge->physics && *bridge->physics) {
            const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity);
            if (id && (*bridge->physics)->hasBody(id->id)) {
                if (const auto *world = ent->scene->registry().try_get<WorldTransformComponent>(ent->entity)) {
                    const shared::Vec2 worldPos{world->world[2][0], world->world[2][1]};
                    const float worldRot = std::atan2(world->world[0][1], world->world[0][0]);
                    (*bridge->physics)->setBodyTransform(id->id, worldPos, worldRot);
                }
            }
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetChildren(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    lua_newtable(L);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return 1;
    }
    const std::vector<entt::entity> children = ent->scene->getChildren(ent->entity);
    for (std::size_t i = 0; i < children.size(); ++i) {
        pushEntity(L, ent->scene, children[i]);
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

int entityFindChild(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *name = luaL_checkstring(L, 2);
    const bool recursive = !lua_isnoneornil(L, 3) && lua_toboolean(L, 3) != 0;
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnil(L);
        return 1;
    }
    const entt::entity child = ent->scene->findChild(ent->entity, name, recursive);
    if (child == entt::null) {
        lua_pushnil(L);
        return 1;
    }
    pushEntity(L, ent->scene, child);
    return 1;
}

int entityFindByPath(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *path = luaL_checkstring(L, 2);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnil(L);
        return 1;
    }
    const entt::entity found = ent->scene->findByPath(ent->entity, path);
    if (found == entt::null) {
        lua_pushnil(L);
        return 1;
    }
    pushEntity(L, ent->scene, found);
    return 1;
}

int entityIsDescendantOf(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto *ancestor = checkEntity(L, 2);
    if (!ent->scene || !ancestor->scene || ent->scene != ancestor->scene) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, ent->scene->isDescendantOf(ent->entity, ancestor->entity) ? 1 : 0);
    return 1;
}

int entityIsEnabled(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, ent->scene->isEntityEnabled(ent->entity) ? 1 : 0);
    return 1;
}

int entitySetEnabled(lua_State *L)
{
    auto *ent = checkEntity(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    ent->scene->setEntityEnabled(ent->entity, enabled);
    lua_pushboolean(L, 1);
    return 1;
}

int entityIsVisibleInHierarchy(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, ent->scene->isEntityVisibleInHierarchy(ent->entity) ? 1 : 0);
    return 1;
}

int entityIsEnabledInHierarchy(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, ent->scene->isEntityEnabledInHierarchy(ent->entity) ? 1 : 0);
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
                        pushEntity(L, scene, entity);
                        return;
                    }
                }
                lua_pushnil(L);
            }
        },
        arg);
}

namespace
{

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
        if (auto *ent = static_cast<EntityUserdata *>(luaL_testudata(L, absIndex, kEntityMetatable))) {
            if (ent->scene && ent->scene->registry().valid(ent->entity)) {
                if (const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity)) {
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

} // namespace

int entityConnectSignal(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *signalName = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TFUNCTION);

    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->signals || !*bridge->signals || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushinteger(L, static_cast<lua_Integer>(kInvalidSignalConnectionId));
        return 1;
    }

    const auto *emitterId = ent->scene->registry().try_get<IdComponent>(ent->entity);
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

int entityDisconnectSignal(lua_State *L)
{
    (void)checkEntity(L, 1);
    const auto id = static_cast<SignalConnectionId>(luaL_checkinteger(L, 2));
    EngineBridge *bridge = getBridge(L);
    const bool removed = (bridge && bridge->signals && *bridge->signals) ? (*bridge->signals)->disconnect(id) : false;
    lua_pushboolean(L, removed ? 1 : 0);
    return 1;
}

int entityEmitSignal(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *signalName = luaL_checkstring(L, 2);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->signals || !*bridge->signals || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return 0;
    }

    const auto *emitterId = ent->scene->registry().try_get<IdComponent>(ent->entity);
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

} // namespace detail

namespace
{

const luaL_Reg kSceneFunctions[] = {
    {"findEntity", sceneFindEntity},
    {"findEntityByName", sceneFindEntityByName},
    {"createEntity", sceneCreateEntity},
    {"spawn", sceneSpawn},
    {"destroy", sceneDestroy},
    {"change", sceneChange},
    {"reload", sceneReload},
    {"getCurrentPath", sceneGetCurrentPath},
    {"setLightingEnabled", sceneSetLightingEnabled},
    {"isLightingEnabled", sceneIsLightingEnabled},
    {"setAmbientColor", sceneSetAmbientColor},
    {"getAmbientColor", sceneGetAmbientColor},
    {"setAmbientIntensity", sceneSetAmbientIntensity},
    {"getAmbientIntensity", sceneGetAmbientIntensity},
    {"setLightingQuality", sceneSetLightingQuality},
    {"getLightingQuality", sceneGetLightingQuality},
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

    luaL_newmetatable(m_lua, kEntityMetatable);
    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kEntityMethods, 0);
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

entt::entity ScriptEngine::spawnPrefab(const std::string &path, const shared::Transform2D &rootTransform, bool applyRootTransform, shared::EntityId parentId)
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

entt::entity ScriptEngine::createEntity(const std::string &name, const shared::Transform2D &transform, shared::EntityId parentId)
{
    if (!m_scene) {
        logMessage(ScriptLogLevel::Error, "cannot create entity: no active scene");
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
        if (m_scene != nullptr && !m_scene->isEntityEnabledInHierarchy(entity)) {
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
        if (m_scene != nullptr && !m_scene->isEntityEnabledInHierarchy(entity)) {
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

    pushEntity(m_lua, &scene, entity);
    lua_setfield(m_lua, -2, "entity");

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
