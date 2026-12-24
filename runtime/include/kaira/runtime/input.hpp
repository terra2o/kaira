// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <glm/vec2.hpp>

#include <cstddef>
#include <string>

namespace kaira::runtime
{

struct InputState;

/// backend-agnostic keyboard key codes
enum class KeyCode {
    Unknown,
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    Num0,
    Num1,
    Num2,
    Num3,
    Num4,
    Num5,
    Num6,
    Num7,
    Num8,
    Num9,
    Escape,
    Enter,
    Space,
    Tab,
    Backspace,
    Delete,
    Up,
    Down,
    Left,
    Right,
    LShift,
    RShift,
    LCtrl,
    RCtrl,
    LAlt,
    RAlt,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Count,
};

/// backend-agnostic mouse button identifiers
enum class MouseButton {
    Left,
    Middle,
    Right,
    X1,
    X2,
    Count,
};

/// backend-agnostic gamepad button identifiers
enum class GamepadButton {
    South,
    East,
    West,
    North,
    Back,
    Guide,
    Start,
    LeftStick,
    RightStick,
    LeftShoulder,
    RightShoulder,
    DPadUp,
    DPadDown,
    DPadLeft,
    DPadRight,
    Count,
};

/// backend-agnostic gamepad axis identifiers
enum class GamepadAxis {
    LeftX,
    LeftY,
    RightX,
    RightY,
    LeftTrigger,
    RightTrigger,
    Count,
};

/// read-only query view over the runtime's current-frame input state
class Input
{
public:
    explicit Input(const InputState *state);

    /// returns true while the given key is held down
    [[nodiscard]] bool isKeyDown(KeyCode key) const;
    /// returns true only on the frame the given key transitioned to down
    [[nodiscard]] bool isKeyPressed(KeyCode key) const;
    /// returns true only on the frame the given key transitioned to up
    [[nodiscard]] bool isKeyReleased(KeyCode key) const;
    /// returns the UTF-8 text typed during the current frame (preserves letter case)
    [[nodiscard]] const std::string &textInput() const;
    /// returns true if the given ASCII character was typed this frame; set caseSensitive to false to ignore case
    [[nodiscard]] bool isCharPressed(char ch, bool caseSensitive = false) const;

    /// returns true while the given mouse button is held down
    [[nodiscard]] bool isMouseButtonDown(MouseButton button) const;
    /// returns true only on the frame the given mouse button transitioned to down
    [[nodiscard]] bool isMouseButtonPressed(MouseButton button) const;
    /// returns true only on the frame the given mouse button transitioned to up
    [[nodiscard]] bool isMouseButtonReleased(MouseButton button) const;

    /// returns the current pointer position in window coordinates
    [[nodiscard]] glm::vec2 mousePosition() const;
    /// returns the accumulated pointer movement since the previous frame
    [[nodiscard]] glm::vec2 mouseDelta() const;
    /// returns the accumulated mouse wheel scroll offset for the current frame
    [[nodiscard]] glm::vec2 scrollDelta() const;

    /// returns the number of currently connected gamepads
    [[nodiscard]] std::size_t gamepadCount() const;
    /// returns true if a gamepad is connected at the given slot index
    [[nodiscard]] bool isGamepadConnected(std::size_t index) const;
    /// returns true while the given gamepad button is held down
    [[nodiscard]] bool isGamepadButtonDown(std::size_t index, GamepadButton button) const;
    /// returns true only on the frame the given gamepad button transitioned to down
    [[nodiscard]] bool isGamepadButtonPressed(std::size_t index, GamepadButton button) const;
    /// returns true only on the frame the given gamepad button transitioned to up
    [[nodiscard]] bool isGamepadButtonReleased(std::size_t index, GamepadButton button) const;
    /// returns the normalized axis value in [-1, 1] (or 0 if disconnected)
    [[nodiscard]] float gamepadAxis(std::size_t index, GamepadAxis axis) const;

private:
    const InputState *m_state = nullptr;
};

} // namespace kaira::runtime
