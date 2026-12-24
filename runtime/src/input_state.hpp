// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace kaira::runtime
{

/// internal per-frame snapshot of SDL3 keyboard, mouse, and scroll state
struct InputState {
    static constexpr std::size_t kMaxKeys = SDL_SCANCODE_COUNT;
    static constexpr std::size_t kMaxMouseButtons = 8;

    std::array<bool, kMaxKeys> keysDown{};
    std::array<bool, kMaxKeys> keysPressed{};
    std::array<bool, kMaxKeys> keysReleased{};

    std::array<bool, kMaxMouseButtons> mouseButtonsDown{};
    std::array<bool, kMaxMouseButtons> mouseButtonsPressed{};
    std::array<bool, kMaxMouseButtons> mouseButtonsReleased{};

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
        mouseDeltaX = 0.0f;
        mouseDeltaY = 0.0f;
        scrollX = 0.0f;
        scrollY = 0.0f;
    }

    /// clears all held inputs so keys and buttons do not stick after losing focus
    void clearHeld()
    {
        keysDown.fill(false);
        mouseButtonsDown.fill(false);
    }

    /// resets held, transient, and positional input state
    void reset()
    {
        beginFrame();
        clearHeld();
        mouseX = 0.0f;
        mouseY = 0.0f;
    }

    void handleEvent(const SDL_Event &event)
    {
        switch (event.type) {
        case SDL_EVENT_KEY_DOWN: {
            const auto scancode = static_cast<std::size_t>(event.key.scancode);
            if (scancode < kMaxKeys && !event.key.repeat) {
                if (!keysDown[scancode]) {
                    keysPressed[scancode] = true;
                }
                keysDown[scancode] = true;
            }
            break;
        }
        case SDL_EVENT_KEY_UP: {
            const auto scancode = static_cast<std::size_t>(event.key.scancode);
            if (scancode < kMaxKeys) {
                if (keysDown[scancode]) {
                    keysReleased[scancode] = true;
                }
                keysDown[scancode] = false;
            }
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            const auto button = static_cast<std::size_t>(event.button.button);
            mouseX = event.button.x;
            mouseY = event.button.y;
            if (button < kMaxMouseButtons) {
                if (!mouseButtonsDown[button]) {
                    mouseButtonsPressed[button] = true;
                }
                mouseButtonsDown[button] = true;
            }
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            const auto button = static_cast<std::size_t>(event.button.button);
            mouseX = event.button.x;
            mouseY = event.button.y;
            if (button < kMaxMouseButtons) {
                if (mouseButtonsDown[button]) {
                    mouseButtonsReleased[button] = true;
                }
                mouseButtonsDown[button] = false;
            }
            break;
        }
        case SDL_EVENT_MOUSE_MOTION:
            mouseX = event.motion.x;
            mouseY = event.motion.y;
            mouseDeltaX += event.motion.xrel;
            mouseDeltaY += event.motion.yrel;
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            float dx = event.wheel.x;
            float dy = event.wheel.y;
            if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                dx = -dx;
                dy = -dy;
            }
            scrollX += dx;
            scrollY += dy;
            break;
        }
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            clearHeld();
            break;
        default:
            break;
        }
    }
};

} // namespace kaira::runtime
