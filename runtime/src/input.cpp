// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/input.hpp"
#include "input_state.hpp"

#include <SDL3/SDL.h>

#include <cctype>

namespace kaira::runtime
{

SDL_Scancode toSdlScancode(KeyCode key)
{
    switch (key) {
    case KeyCode::A:
        return SDL_SCANCODE_A;
    case KeyCode::B:
        return SDL_SCANCODE_B;
    case KeyCode::C:
        return SDL_SCANCODE_C;
    case KeyCode::D:
        return SDL_SCANCODE_D;
    case KeyCode::E:
        return SDL_SCANCODE_E;
    case KeyCode::F:
        return SDL_SCANCODE_F;
    case KeyCode::G:
        return SDL_SCANCODE_G;
    case KeyCode::H:
        return SDL_SCANCODE_H;
    case KeyCode::I:
        return SDL_SCANCODE_I;
    case KeyCode::J:
        return SDL_SCANCODE_J;
    case KeyCode::K:
        return SDL_SCANCODE_K;
    case KeyCode::L:
        return SDL_SCANCODE_L;
    case KeyCode::M:
        return SDL_SCANCODE_M;
    case KeyCode::N:
        return SDL_SCANCODE_N;
    case KeyCode::O:
        return SDL_SCANCODE_O;
    case KeyCode::P:
        return SDL_SCANCODE_P;
    case KeyCode::Q:
        return SDL_SCANCODE_Q;
    case KeyCode::R:
        return SDL_SCANCODE_R;
    case KeyCode::S:
        return SDL_SCANCODE_S;
    case KeyCode::T:
        return SDL_SCANCODE_T;
    case KeyCode::U:
        return SDL_SCANCODE_U;
    case KeyCode::V:
        return SDL_SCANCODE_V;
    case KeyCode::W:
        return SDL_SCANCODE_W;
    case KeyCode::X:
        return SDL_SCANCODE_X;
    case KeyCode::Y:
        return SDL_SCANCODE_Y;
    case KeyCode::Z:
        return SDL_SCANCODE_Z;
    case KeyCode::Num0:
        return SDL_SCANCODE_0;
    case KeyCode::Num1:
        return SDL_SCANCODE_1;
    case KeyCode::Num2:
        return SDL_SCANCODE_2;
    case KeyCode::Num3:
        return SDL_SCANCODE_3;
    case KeyCode::Num4:
        return SDL_SCANCODE_4;
    case KeyCode::Num5:
        return SDL_SCANCODE_5;
    case KeyCode::Num6:
        return SDL_SCANCODE_6;
    case KeyCode::Num7:
        return SDL_SCANCODE_7;
    case KeyCode::Num8:
        return SDL_SCANCODE_8;
    case KeyCode::Num9:
        return SDL_SCANCODE_9;
    case KeyCode::Escape:
        return SDL_SCANCODE_ESCAPE;
    case KeyCode::Enter:
        return SDL_SCANCODE_RETURN;
    case KeyCode::Space:
        return SDL_SCANCODE_SPACE;
    case KeyCode::Tab:
        return SDL_SCANCODE_TAB;
    case KeyCode::Backspace:
        return SDL_SCANCODE_BACKSPACE;
    case KeyCode::Delete:
        return SDL_SCANCODE_DELETE;
    case KeyCode::Up:
        return SDL_SCANCODE_UP;
    case KeyCode::Down:
        return SDL_SCANCODE_DOWN;
    case KeyCode::Left:
        return SDL_SCANCODE_LEFT;
    case KeyCode::Right:
        return SDL_SCANCODE_RIGHT;
    case KeyCode::LShift:
        return SDL_SCANCODE_LSHIFT;
    case KeyCode::RShift:
        return SDL_SCANCODE_RSHIFT;
    case KeyCode::LCtrl:
        return SDL_SCANCODE_LCTRL;
    case KeyCode::RCtrl:
        return SDL_SCANCODE_RCTRL;
    case KeyCode::LAlt:
        return SDL_SCANCODE_LALT;
    case KeyCode::RAlt:
        return SDL_SCANCODE_RALT;
    case KeyCode::F1:
        return SDL_SCANCODE_F1;
    case KeyCode::F2:
        return SDL_SCANCODE_F2;
    case KeyCode::F3:
        return SDL_SCANCODE_F3;
    case KeyCode::F4:
        return SDL_SCANCODE_F4;
    case KeyCode::F5:
        return SDL_SCANCODE_F5;
    case KeyCode::F6:
        return SDL_SCANCODE_F6;
    case KeyCode::F7:
        return SDL_SCANCODE_F7;
    case KeyCode::F8:
        return SDL_SCANCODE_F8;
    case KeyCode::F9:
        return SDL_SCANCODE_F9;
    case KeyCode::F10:
        return SDL_SCANCODE_F10;
    case KeyCode::F11:
        return SDL_SCANCODE_F11;
    case KeyCode::F12:
        return SDL_SCANCODE_F12;
    case KeyCode::Unknown:
    case KeyCode::Count:
        return SDL_SCANCODE_UNKNOWN;
    }
    return SDL_SCANCODE_UNKNOWN;
}

std::size_t toSdlMouseButton(MouseButton button)
{
    switch (button) {
    case MouseButton::Left:
        return SDL_BUTTON_LEFT;
    case MouseButton::Middle:
        return SDL_BUTTON_MIDDLE;
    case MouseButton::Right:
        return SDL_BUTTON_RIGHT;
    case MouseButton::X1:
        return SDL_BUTTON_X1;
    case MouseButton::X2:
        return SDL_BUTTON_X2;
    case MouseButton::Count:
        return InputState::kMaxMouseButtons;
    }
    return InputState::kMaxMouseButtons;
}

namespace
{

std::size_t toSdlGamepadButton(GamepadButton button)
{
    switch (button) {
    case GamepadButton::South:
        return SDL_GAMEPAD_BUTTON_SOUTH;
    case GamepadButton::East:
        return SDL_GAMEPAD_BUTTON_EAST;
    case GamepadButton::West:
        return SDL_GAMEPAD_BUTTON_WEST;
    case GamepadButton::North:
        return SDL_GAMEPAD_BUTTON_NORTH;
    case GamepadButton::Back:
        return SDL_GAMEPAD_BUTTON_BACK;
    case GamepadButton::Guide:
        return SDL_GAMEPAD_BUTTON_GUIDE;
    case GamepadButton::Start:
        return SDL_GAMEPAD_BUTTON_START;
    case GamepadButton::LeftStick:
        return SDL_GAMEPAD_BUTTON_LEFT_STICK;
    case GamepadButton::RightStick:
        return SDL_GAMEPAD_BUTTON_RIGHT_STICK;
    case GamepadButton::LeftShoulder:
        return SDL_GAMEPAD_BUTTON_LEFT_SHOULDER;
    case GamepadButton::RightShoulder:
        return SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER;
    case GamepadButton::DPadUp:
        return SDL_GAMEPAD_BUTTON_DPAD_UP;
    case GamepadButton::DPadDown:
        return SDL_GAMEPAD_BUTTON_DPAD_DOWN;
    case GamepadButton::DPadLeft:
        return SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    case GamepadButton::DPadRight:
        return SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    case GamepadButton::Count:
        return GamepadState::kMaxButtons;
    }
    return GamepadState::kMaxButtons;
}

std::size_t toSdlGamepadAxis(GamepadAxis axis)
{
    switch (axis) {
    case GamepadAxis::LeftX:
        return SDL_GAMEPAD_AXIS_LEFTX;
    case GamepadAxis::LeftY:
        return SDL_GAMEPAD_AXIS_LEFTY;
    case GamepadAxis::RightX:
        return SDL_GAMEPAD_AXIS_RIGHTX;
    case GamepadAxis::RightY:
        return SDL_GAMEPAD_AXIS_RIGHTY;
    case GamepadAxis::LeftTrigger:
        return SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
    case GamepadAxis::RightTrigger:
        return SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    case GamepadAxis::Count:
        return GamepadState::kMaxAxes;
    }
    return GamepadState::kMaxAxes;
}

} // namespace

Input::Input(const InputState *state)
    : m_state(state)
{
}

bool Input::isKeyDown(KeyCode key) const
{
    if (!m_state) {
        return false;
    }
    const auto scancode = static_cast<std::size_t>(toSdlScancode(key));
    return scancode != SDL_SCANCODE_UNKNOWN && scancode < InputState::kMaxKeys && m_state->keysDown[scancode];
}

bool Input::isKeyPressed(KeyCode key) const
{
    if (!m_state) {
        return false;
    }
    const auto scancode = static_cast<std::size_t>(toSdlScancode(key));
    return scancode != SDL_SCANCODE_UNKNOWN && scancode < InputState::kMaxKeys && m_state->keysPressed[scancode];
}

bool Input::isKeyReleased(KeyCode key) const
{
    if (!m_state) {
        return false;
    }
    const auto scancode = static_cast<std::size_t>(toSdlScancode(key));
    return scancode != SDL_SCANCODE_UNKNOWN && scancode < InputState::kMaxKeys && m_state->keysReleased[scancode];
}

const std::string &Input::textInput() const
{
    static const std::string kEmpty;
    return m_state ? m_state->textInput : kEmpty;
}

bool Input::isCharPressed(char ch, bool caseSensitive) const
{
    if (!m_state || m_state->textInput.empty()) {
        return false;
    }
    if (caseSensitive) {
        return m_state->textInput.find(ch) != std::string::npos;
    }
    const int target = std::tolower(static_cast<unsigned char>(ch));
    for (char c : m_state->textInput) {
        if (std::tolower(static_cast<unsigned char>(c)) == target) {
            return true;
        }
    }
    return false;
}

bool Input::isMouseButtonDown(MouseButton button) const
{
    if (!m_state) {
        return false;
    }
    const std::size_t idx = toSdlMouseButton(button);
    return idx < InputState::kMaxMouseButtons && m_state->mouseButtonsDown[idx];
}

bool Input::isMouseButtonPressed(MouseButton button) const
{
    if (!m_state) {
        return false;
    }
    const std::size_t idx = toSdlMouseButton(button);
    return idx < InputState::kMaxMouseButtons && m_state->mouseButtonsPressed[idx];
}

bool Input::isMouseButtonReleased(MouseButton button) const
{
    if (!m_state) {
        return false;
    }
    const std::size_t idx = toSdlMouseButton(button);
    return idx < InputState::kMaxMouseButtons && m_state->mouseButtonsReleased[idx];
}

glm::vec2 Input::mousePosition() const
{
    if (!m_state) {
        return {0.0f, 0.0f};
    }
    return {m_state->mouseX, m_state->mouseY};
}

glm::vec2 Input::mouseDelta() const
{
    if (!m_state) {
        return {0.0f, 0.0f};
    }
    return {m_state->mouseDeltaX, m_state->mouseDeltaY};
}

glm::vec2 Input::scrollDelta() const
{
    if (!m_state) {
        return {0.0f, 0.0f};
    }
    return {m_state->scrollX, m_state->scrollY};
}

std::size_t Input::gamepadCount() const
{
    return m_state ? m_state->gamepads.size() : 0;
}

bool Input::isGamepadConnected(std::size_t index) const
{
    return m_state && index < m_state->gamepads.size();
}

bool Input::isGamepadButtonDown(std::size_t index, GamepadButton button) const
{
    if (!m_state || index >= m_state->gamepads.size()) {
        return false;
    }
    const std::size_t idx = toSdlGamepadButton(button);
    return idx < GamepadState::kMaxButtons && m_state->gamepads[index].buttonsDown[idx];
}

bool Input::isGamepadButtonPressed(std::size_t index, GamepadButton button) const
{
    if (!m_state || index >= m_state->gamepads.size()) {
        return false;
    }
    const std::size_t idx = toSdlGamepadButton(button);
    return idx < GamepadState::kMaxButtons && m_state->gamepads[index].buttonsPressed[idx];
}

bool Input::isGamepadButtonReleased(std::size_t index, GamepadButton button) const
{
    if (!m_state || index >= m_state->gamepads.size()) {
        return false;
    }
    const std::size_t idx = toSdlGamepadButton(button);
    return idx < GamepadState::kMaxButtons && m_state->gamepads[index].buttonsReleased[idx];
}

float Input::gamepadAxis(std::size_t index, GamepadAxis axis) const
{
    if (!m_state || index >= m_state->gamepads.size()) {
        return 0.0f;
    }
    const std::size_t idx = toSdlGamepadAxis(axis);
    if (idx >= GamepadState::kMaxAxes) {
        return 0.0f;
    }
    return m_state->gamepads[index].axes[idx];
}

} // namespace kaira::runtime
