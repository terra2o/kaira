// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "rmlui_theme_icons.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace kaira::runtime
{

namespace
{

constexpr uint32_t kIconSize = 24;

float distanceToSegment(float px, float py, float ax, float ay, float bx, float by)
{
    const float abx = bx - ax;
    const float aby = by - ay;
    const float apx = px - ax;
    const float apy = py - ay;
    const float abLenSq = abx * abx + aby * aby;
    const float t = abLenSq > 0.0f ? std::clamp((apx * abx + apy * aby) / abLenSq, 0.0f, 1.0f) : 0.0f;
    const float dx = apx - abx * t;
    const float dy = apy - aby * t;
    return std::sqrt(dx * dx + dy * dy);
}

uint8_t coverageFromSignedDistance(float dist, float halfStroke)
{
    // 1px anti-aliased falloff around the edge
    const float alpha = std::clamp(0.5f + (halfStroke - dist), 0.0f, 1.0f);
    return static_cast<uint8_t>(std::lround(alpha * 255.0f));
}

template<typename AlphaFn>
void rasterizeWhiteGlyph(uint32_t size, BuiltinUiIcon &outIcon, AlphaFn &&alphaFn)
{
    outIcon.width = size;
    outIcon.height = size;
    outIcon.rgbaPremultiplied.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4u, 0u);

    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const uint8_t a = alphaFn(px, py);
            const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)) * 4u;
            // premultiplied white glyph: rgb equals alpha
            outIcon.rgbaPremultiplied[idx + 0] = a;
            outIcon.rgbaPremultiplied[idx + 1] = a;
            outIcon.rgbaPremultiplied[idx + 2] = a;
            outIcon.rgbaPremultiplied[idx + 3] = a;
        }
    }
}

void writeColoredDot(uint32_t size, BuiltinUiIcon &outIcon)
{
    outIcon.width = size;
    outIcon.height = size;
    outIcon.rgbaPremultiplied.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4u, 0u);

    const float center = static_cast<float>(size) * 0.5f;
    const float radius = 5.0f;

    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const float dx = px - center;
            const float dy = py - center;
            const float dist = std::sqrt(dx * dx + dy * dy);
            const float alpha = std::clamp(0.5f + (radius - dist), 0.0f, 1.0f);
            // slight top-to-bottom sheen inside the accent dot (#88c2f7 -> #4a90d9)
            const float t = std::clamp((py - (center - radius)) / (2.0f * radius), 0.0f, 1.0f);
            const float r = (136.0f * (1.0f - t) + 74.0f * t) * alpha;
            const float g = (194.0f * (1.0f - t) + 144.0f * t) * alpha;
            const float b = (247.0f * (1.0f - t) + 217.0f * t) * alpha;

            const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)) * 4u;
            outIcon.rgbaPremultiplied[idx + 0] = static_cast<uint8_t>(std::lround(r));
            outIcon.rgbaPremultiplied[idx + 1] = static_cast<uint8_t>(std::lround(g));
            outIcon.rgbaPremultiplied[idx + 2] = static_cast<uint8_t>(std::lround(b));
            outIcon.rgbaPremultiplied[idx + 3] = static_cast<uint8_t>(std::lround(alpha * 255.0f));
        }
    }
}

} // namespace

bool generateBuiltinUiIcon(std::string_view source, BuiltinUiIcon &outIcon)
{
    if (source == "?kaira/check") {
        rasterizeWhiteGlyph(kIconSize, outIcon, [](float px, float py) {
            const float d1 = distanceToSegment(px, py, 5.5f, 12.5f, 10.0f, 17.0f);
            const float d2 = distanceToSegment(px, py, 10.0f, 17.0f, 18.5f, 7.5f);
            return coverageFromSignedDistance(std::min(d1, d2), 1.65f);
        });
        return true;
    }

    if (source == "?kaira/radio_dot") {
        writeColoredDot(kIconSize, outIcon);
        return true;
    }

    if (source == "?kaira/chevron_down") {
        rasterizeWhiteGlyph(kIconSize, outIcon, [](float px, float py) {
            const float d1 = distanceToSegment(px, py, 6.5f, 9.5f, 12.0f, 15.0f);
            const float d2 = distanceToSegment(px, py, 12.0f, 15.0f, 17.5f, 9.5f);
            return coverageFromSignedDistance(std::min(d1, d2), 1.35f);
        });
        return true;
    }

    return false;
}

} // namespace kaira::runtime
