// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "script_bindings_internal.hpp"

#include "kaira/runtime/ui_context.hpp"

#include <string>
#include <variant>

namespace kaira::runtime::detail
{

namespace
{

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

} // namespace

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

} // namespace kaira::runtime::detail
