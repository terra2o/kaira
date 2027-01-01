// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "script_bindings_internal.hpp"

#include "kaira/runtime/input.hpp"
#include "kaira/runtime/runtime_scene.hpp"

#include <cstddef>
#include <string>

namespace kaira::runtime::detail
{

namespace
{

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

int inputIsKeyReleased(lua_State *L)
{
    const Input *input = getInput(getBridge(L));
    const auto key = static_cast<KeyCode>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, (input && input->isKeyReleased(key)) ? 1 : 0);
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

} // namespace

const luaL_Reg kInputFunctions[] = {
    {"isKeyDown", inputIsKeyDown},
    {"isKeyPressed", inputIsKeyPressed},
    {"isKeyReleased", inputIsKeyReleased},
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

} // namespace kaira::runtime::detail
