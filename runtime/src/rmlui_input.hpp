// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/input.hpp"

#include <RmlUi/Core/Input.h>

#include <cstdint>

namespace kaira::runtime
{

/// maps a runtime `KeyCode` to an RmlUi key identifier
[[nodiscard]] Rml::Input::KeyIdentifier toRmlKeyIdentifier(KeyCode key);

/// maps a runtime `MouseButton` to an RmlUi button index, or -1 if unmapped
[[nodiscard]] int toRmlMouseButton(MouseButton button);

/// returns the RmlUi modifier bitmask corresponding to active keyboard modifiers
[[nodiscard]] int buildRmlKeyModifiers(const Input &input);

/// clamps a scissor rectangle in pixels to the given render target extent
struct ClampedScissorRect {
    int32_t x = 0;
    int32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

[[nodiscard]] ClampedScissorRect clampUiScissorRect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t extentWidth, uint32_t extentHeight);

} // namespace kaira::runtime
