// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/script_engine.hpp"

#include "kaira/runtime/input.hpp"
#include "kaira/runtime/physics_world.hpp"
#include "kaira/runtime/runtime_scene.hpp"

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
    RuntimeScene **scene = nullptr;
    const Input **input = nullptr;
    PhysicsWorld2D **physics = nullptr;
    ScriptEngine::LogCallback *log = nullptr;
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

int nodeSetPosition(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
            tr->local.position.x = x;
            tr->local.position.y = y;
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

int nodeSetVisible(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool visible = lua_toboolean(L, 2) != 0;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->visible = visible;
        }
    }
    return 0;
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
        if (const auto *hierarchy = registry.try_get<HierarchyComponent>(node->entity);
            hierarchy != nullptr && hierarchy->parent != shared::kInvalidEntityId) {
            const entt::entity parentEntity = node->scene->findEntity(hierarchy->parent);
            const auto *parentWorld =
                parentEntity != entt::null ? registry.try_get<WorldTransformComponent>(parentEntity) : nullptr;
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

int inputIsKeyDown(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto key = static_cast<KeyCode>(luaL_checkinteger(L, 1));
    const bool down = (bridge && bridge->input && *bridge->input) ? (*bridge->input)->isKeyDown(key) : false;
    lua_pushboolean(L, down ? 1 : 0);
    return 1;
}

int inputIsKeyPressed(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto key = static_cast<KeyCode>(luaL_checkinteger(L, 1));
    const bool pressed = (bridge && bridge->input && *bridge->input) ? (*bridge->input)->isKeyPressed(key) : false;
    lua_pushboolean(L, pressed ? 1 : 0);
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
    {"setVisible", nodeSetVisible},
    {"getVelocity", nodeGetVelocity},
    {"setVelocity", nodeSetVelocity},
    {"getAngularVelocity", nodeGetAngularVelocity},
    {"setAngularVelocity", nodeSetAngularVelocity},
    {"applyForce", nodeApplyForce},
    {"applyImpulse", nodeApplyImpulse},
    {"applyTorque", nodeApplyTorque},
    {"moveAndSlide", nodeMoveAndSlide},
    {"isGrounded", nodeIsGrounded},
    {nullptr, nullptr},
};

const luaL_Reg kSceneFunctions[] = {
    {"findNode", sceneFindNode},
    {nullptr, nullptr},
};

const luaL_Reg kInputFunctions[] = {
    {"isKeyDown", inputIsKeyDown},
    {"isKeyPressed", inputIsKeyPressed},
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
    bridge->scene = &m_scene;
    bridge->input = &m_input;
    bridge->physics = &m_physics;
    bridge->log = &m_logCallback;
    lua_setfield(m_lua, LUA_REGISTRYINDEX, kEngineRegistryKey);

    luaL_newmetatable(m_lua, kNodeMetatable);
    lua_newtable(m_lua);
    luaL_setfuncs(m_lua, kNodeMethods, 0);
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
    const auto bindKey = [this](const char *name, KeyCode code) {
        lua_pushinteger(m_lua, static_cast<lua_Integer>(code));
        lua_setfield(m_lua, -2, name);
    };
    bindKey("A", KeyCode::A);
    bindKey("D", KeyCode::D);
    bindKey("E", KeyCode::E);
    bindKey("Q", KeyCode::Q);
    bindKey("R", KeyCode::R);
    bindKey("S", KeyCode::S);
    bindKey("W", KeyCode::W);
    bindKey("Up", KeyCode::Up);
    bindKey("Down", KeyCode::Down);
    bindKey("Left", KeyCode::Left);
    bindKey("Right", KeyCode::Right);
    bindKey("Space", KeyCode::Space);
    bindKey("Enter", KeyCode::Enter);
    bindKey("Escape", KeyCode::Escape);
    bindKey("LShift", KeyCode::LShift);
    bindKey("RShift", KeyCode::RShift);
    lua_setglobal(m_lua, "Key");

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

void ScriptEngine::setPhysics(PhysicsWorld2D *physics)
{
    m_physics = physics;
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

        if (luaL_loadfile(m_lua, resolvedPath.string().c_str()) != LUA_OK) {
            logMessage(ScriptLogLevel::Error, "lua load error (" + script.scriptPath + "): " + lua_tostring(m_lua, -1));
            lua_pop(m_lua, 1);
            luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
            continue;
        }

        if (!createInstanceFromResult(scene, entity, envRef)) {
            luaL_unref(m_lua, LUA_REGISTRYINDEX, envRef);
        }
    }
}

void ScriptEngine::clearScene()
{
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

void ScriptEngine::update(double deltaTime)
{
    if (!m_lua) {
        return;
    }
    for (const auto &[entity, instance] : m_instances) {
        (void)entity;
        callLifecycle(instance, "onUpdate", 1, deltaTime);
    }
}

void ScriptEngine::fixedUpdate(double fixedDeltaTime)
{
    if (!m_lua) {
        return;
    }
    for (const auto &[entity, instance] : m_instances) {
        (void)entity;
        callLifecycle(instance, "onFixedUpdate", 1, fixedDeltaTime);
    }
}

namespace
{

entt::entity resolvePhysicsOwner(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    entt::entity current = entity;
    for (int depth = 0; depth < 32 && current != entt::null && registry.valid(current); ++depth) {
        if (registry.any_of<Area2DComponent, CharacterBody2DComponent, RigidBody2DComponent, StaticBody2DComponent, AnimatableBody2DComponent>(current)) {
            return current;
        }
        const auto *hierarchy = registry.try_get<HierarchyComponent>(current);
        if (!hierarchy || hierarchy->parent == shared::kInvalidEntityId) {
            break;
        }
        current = scene.findEntity(hierarchy->parent);
    }
    return entity;
}

} // namespace

void ScriptEngine::notifyAreaEnter(shared::EntityId areaEntityId, shared::EntityId visitorEntityId)
{
    dispatchAreaCallback("onAreaEnter", areaEntityId, visitorEntityId);
}

void ScriptEngine::notifyAreaExit(shared::EntityId areaEntityId, shared::EntityId visitorEntityId)
{
    dispatchAreaCallback("onAreaExit", areaEntityId, visitorEntityId);
}

void ScriptEngine::dispatchAreaCallback(const char *functionName, shared::EntityId areaEntityId, shared::EntityId visitorEntityId)
{
    if (!m_lua || !m_scene) {
        return;
    }

    const entt::entity rawArea = m_scene->findEntity(areaEntityId);
    const entt::entity rawVisitor = m_scene->findEntity(visitorEntityId);
    if (rawArea == entt::null || rawVisitor == entt::null) {
        return;
    }

    const entt::entity areaOwner = resolvePhysicsOwner(*m_scene, rawArea);
    const entt::entity visitorOwner = resolvePhysicsOwner(*m_scene, rawVisitor);

    const auto it = m_instances.find(areaOwner);
    if (it != m_instances.end()) {
        callNodeCallback(it->second, functionName, visitorOwner);
    }
}

bool ScriptEngine::callNodeCallback(const ScriptInstance &instance, const char *functionName, entt::entity otherEntity)
{
    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, instance.envRef);
    lua_getfield(m_lua, -1, functionName);
    if (!lua_isfunction(m_lua, -1)) {
        lua_pop(m_lua, 2);
        return true;
    }

    pushNode(m_lua, m_scene, otherEntity);
    if (lua_pcall(m_lua, 1, 0, 0) != LUA_OK) {
        logMessage(ScriptLogLevel::Error, std::string("lua error in ") + functionName + ": " + lua_tostring(m_lua, -1));
        lua_pop(m_lua, 2);
        return false;
    }

    lua_pop(m_lua, 1);
    return true;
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

bool ScriptEngine::createInstanceFromResult(RuntimeScene &scene, entt::entity entity, int envRef)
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
    instance.readyCalled = callLifecycle(instance, "onReady", 0);
    m_instances.emplace(entity, instance);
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
