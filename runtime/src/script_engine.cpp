// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/script_engine.hpp"

#include "kaira/runtime/input.hpp"
#include "kaira/runtime/runtime_scene.hpp"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <filesystem>
#include <sstream>
#include <string>

namespace kaira::runtime
{

namespace
{

constexpr const char *kNodeMetatable = "kaira.Node";
constexpr const char *kEngineRegistryKey = "kaira.ScriptEngine";

struct NodeUserdata {
    RuntimeScene *scene = nullptr;
    entt::entity entity = entt::null;
};

struct EngineBridge {
    RuntimeScene **scene = nullptr;
    const Input **input = nullptr;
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
    {"setPosition", nodeSetPosition},
    {"getRotation", nodeGetRotation},
    {"setRotation", nodeSetRotation},
    {"getScale", nodeGetScale},
    {"setScale", nodeSetScale},
    {"setColor", nodeSetColor},
    {"setVisible", nodeSetVisible},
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

        const int envRef = createEntityEnvironment(scene, entity);

        if (luaL_loadfile(m_lua, resolvedPath.string().c_str()) != LUA_OK) {
            logMessage(ScriptLogLevel::Error,
                       "lua load error (" + script.scriptPath + "): " + lua_tostring(m_lua, -1));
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

bool ScriptEngine::loadScriptString(RuntimeScene &scene,
                                    entt::entity entity,
                                    const std::string &source,
                                    const std::string &chunkName)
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

    const int envRef = createEntityEnvironment(scene, entity);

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

void ScriptEngine::logMessage(ScriptLogLevel level, const std::string &message) const
{
    if (m_logCallback) {
        m_logCallback(level, message);
    }
}

int ScriptEngine::createEntityEnvironment(RuntimeScene &scene, entt::entity entity)
{
    lua_newtable(m_lua);
    lua_newtable(m_lua);
    lua_pushglobaltable(m_lua);
    lua_setfield(m_lua, -2, "__index");
    lua_setmetatable(m_lua, -2);

    pushNode(m_lua, &scene, entity);
    lua_setfield(m_lua, -2, "node");

    return luaL_ref(m_lua, LUA_REGISTRYINDEX);
}

bool ScriptEngine::callLifecycle(const ScriptInstance &instance,
                                 const char *functionName,
                                 int argCount,
                                 double argValue)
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

    ScriptInstance instance;
    instance.entity = entity;
    instance.envRef = envRef;
    instance.readyCalled = callLifecycle(instance, "onReady", 0);
    m_instances.emplace(entity, instance);
    return true;
}

} // namespace kaira::runtime
