// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/input.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kaira::runtime
{

SDL_Scancode toSdlScancode(KeyCode key);
std::size_t toSdlMouseButton(MouseButton button);

/// internal per-gamepad button and axis state
struct GamepadState {
    static constexpr std::size_t kMaxButtons = SDL_GAMEPAD_BUTTON_COUNT;
    static constexpr std::size_t kMaxAxes = SDL_GAMEPAD_AXIS_COUNT;

    SDL_Gamepad *handle = nullptr;
    SDL_JoystickID id = 0;
    std::array<bool, kMaxButtons> buttonsDown{};
    std::array<bool, kMaxButtons> buttonsPressed{};
    std::array<bool, kMaxButtons> buttonsReleased{};
    std::array<float, kMaxAxes> axes{};
};

/// internal per-frame snapshot of SDL3 keyboard, mouse, scroll, and gamepad state
struct InputState {
    static constexpr std::size_t kMaxKeys = SDL_SCANCODE_COUNT;
    static constexpr std::size_t kMaxMouseButtons = 8;
    static constexpr float kDefaultAxisDeadzone = 0.15f;

    std::array<bool, kMaxKeys> keysDown{};
    std::array<bool, kMaxKeys> keysPressed{};
    std::array<bool, kMaxKeys> keysReleased{};

    std::array<bool, kMaxMouseButtons> mouseButtonsDown{};
    std::array<bool, kMaxMouseButtons> mouseButtonsPressed{};
    std::array<bool, kMaxMouseButtons> mouseButtonsReleased{};

    std::vector<GamepadState> gamepads;
    std::string textInput;

    float mouseX = 0.0f;
    float mouseY = 0.0f;
    float mouseDeltaX = 0.0f;
    float mouseDeltaY = 0.0f;
    float scrollX = 0.0f;
    float scrollY = 0.0f;

    /// clears edge-triggered flags and per-frame deltas before polling new events
    void beginFrame()
    {
        keysPressed.fill(false);
        keysReleased.fill(false);
        mouseButtonsPressed.fill(false);
        mouseButtonsReleased.fill(false);
        for (auto &pad : gamepads) {
            pad.buttonsPressed.fill(false);
            pad.buttonsReleased.fill(false);
        }
        mouseDeltaX = 0.0f;
        mouseDeltaY = 0.0f;
        scrollX = 0.0f;
        scrollY = 0.0f;
        textInput.clear();
    }

    /// clears all held inputs so keys, buttons, and sticks do not stick after losing focus
    void clearHeld()
    {
        keysDown.fill(false);
        mouseButtonsDown.fill(false);
        for (auto &pad : gamepads) {
            pad.buttonsDown.fill(false);
            pad.axes.fill(0.0f);
        }
    }

    /// opens any gamepads that were already connected before init
    void openExistingGamepads()
    {
        int count = 0;
        SDL_JoystickID *ids = SDL_GetGamepads(&count);
        if (!ids) {
            return;
        }
        for (int i = 0; i < count; ++i) {
            addGamepad(ids[i]);
        }
        SDL_free(ids);
    }

    /// closes all open gamepad handles and clears the tracked list
    void closeGamepads()
    {
        for (auto &pad : gamepads) {
            if (pad.handle) {
                SDL_CloseGamepad(pad.handle);
                pad.handle = nullptr;
            }
        }
        gamepads.clear();
    }

    /// resets held, transient, positional, and gamepad input state
    void reset()
    {
        closeGamepads();
        beginFrame();
        clearHeld();
        mouseX = 0.0f;
        mouseY = 0.0f;
    }

    GamepadState *findGamepad(SDL_JoystickID id)
    {
        for (auto &pad : gamepads) {
            if (pad.id == id) {
                return &pad;
            }
        }
        return nullptr;
    }

    void addGamepad(SDL_JoystickID id)
    {
        if (findGamepad(id)) {
            return;
        }
        SDL_Gamepad *handle = SDL_OpenGamepad(id);
        if (!handle) {
            return;
        }
        GamepadState state;
        state.handle = handle;
        state.id = id;
        gamepads.push_back(state);
    }

    void removeGamepad(SDL_JoystickID id)
    {
        for (auto it = gamepads.begin(); it != gamepads.end(); ++it) {
            if (it->id == id) {
                if (it->handle) {
                    SDL_CloseGamepad(it->handle);
                }
                gamepads.erase(it);
                return;
            }
        }
    }

    static float normalizeAxis(Sint16 rawValue)
    {
        const float value = std::clamp(static_cast<float>(rawValue) / 32767.0f, -1.0f, 1.0f);
        if (std::fabs(value) < kDefaultAxisDeadzone) {
            return 0.0f;
        }
        return value;
    }

    void setKeyState(SDL_Scancode scancode, bool down, bool repeat)
    {
        const auto idx = static_cast<std::size_t>(scancode);
        if (idx >= kMaxKeys) {
            return;
        }
        if (down) {
            if (!repeat) {
                if (!keysDown[idx]) {
                    keysPressed[idx] = true;
                }
                keysDown[idx] = true;
            }
        } else {
            if (keysDown[idx]) {
                keysReleased[idx] = true;
            }
            keysDown[idx] = false;
        }
    }

    void setMouseButtonState(std::size_t button, bool down, float x, float y)
    {
        mouseX = x;
        mouseY = y;
        if (button >= kMaxMouseButtons) {
            return;
        }
        if (down) {
            if (!mouseButtonsDown[button]) {
                mouseButtonsPressed[button] = true;
            }
            mouseButtonsDown[button] = true;
        } else {
            if (mouseButtonsDown[button]) {
                mouseButtonsReleased[button] = true;
            }
            mouseButtonsDown[button] = false;
        }
    }

    void addMouseMotion(float x, float y, float dx, float dy)
    {
        mouseX = x;
        mouseY = y;
        mouseDeltaX += dx;
        mouseDeltaY += dy;
    }

    void addScroll(float dx, float dy)
    {
        scrollX += dx;
        scrollY += dy;
    }

    void appendTextInput(std::string_view utf8Text)
    {
        textInput.append(utf8Text);
    }

    void handleEvent(const SDL_Event &event)
    {
        switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
            setKeyState(event.key.scancode, true, event.key.repeat);
            break;
        case SDL_EVENT_KEY_UP:
            setKeyState(event.key.scancode, false, false);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            setMouseButtonState(static_cast<std::size_t>(event.button.button), true, event.button.x, event.button.y);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            setMouseButtonState(static_cast<std::size_t>(event.button.button), false, event.button.x, event.button.y);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            addMouseMotion(event.motion.x, event.motion.y, event.motion.xrel, event.motion.yrel);
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            float dx = event.wheel.x;
            float dy = event.wheel.y;
            if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                dx = -dx;
                dy = -dy;
            }
            addScroll(dx, dy);
            break;
        }
        case SDL_EVENT_GAMEPAD_ADDED:
            addGamepad(event.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            removeGamepad(event.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
            if (auto *pad = findGamepad(event.gbutton.which)) {
                const auto button = static_cast<std::size_t>(event.gbutton.button);
                if (button < GamepadState::kMaxButtons) {
                    if (!pad->buttonsDown[button]) {
                        pad->buttonsPressed[button] = true;
                    }
                    pad->buttonsDown[button] = true;
                }
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            if (auto *pad = findGamepad(event.gbutton.which)) {
                const auto button = static_cast<std::size_t>(event.gbutton.button);
                if (button < GamepadState::kMaxButtons) {
                    if (pad->buttonsDown[button]) {
                        pad->buttonsReleased[button] = true;
                    }
                    pad->buttonsDown[button] = false;
                }
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            if (auto *pad = findGamepad(event.gaxis.which)) {
                const auto axis = static_cast<std::size_t>(event.gaxis.axis);
                if (axis < GamepadState::kMaxAxes) {
                    pad->axes[axis] = normalizeAxis(event.gaxis.value);
                }
            }
            break;
        }
        case SDL_EVENT_TEXT_INPUT:
            if (event.text.text) {
                textInput.append(event.text.text);
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            clearHeld();
            break;
        default:
            break;
        }
    }
};

} // namespace kaira::runtime
