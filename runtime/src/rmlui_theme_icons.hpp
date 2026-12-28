// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace kaira::runtime
{

/// premultiplied RGBA bitmap generated for built-in `?kaira/...` UI theme glyphs
struct BuiltinUiIcon {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgbaPremultiplied;
};

/// generates a built-in UI glyph for `?kaira/...` texture sources; returns false if unknown
bool generateBuiltinUiIcon(std::string_view source, BuiltinUiIcon &outIcon);

} // namespace kaira::runtime
