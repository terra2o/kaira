// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/math.hpp"

#include <algorithm>

namespace kaira::shared
{

/// 2D orthographic camera providing projection and view matrices for rendering and editor tools
class Camera2D
{
public:
    /// camera center position in world units
    Vec2 position{0.0f, 0.0f};
    /// camera rotation around the Z axis in radians
    float rotation = 0.0f;
    /// zoom factor (> 1 zooms in, < 1 zooms out)
    float zoom = 1.0f;
    /// viewport width in pixels (or logical units)
    float viewportWidth = 1280.0f;
    /// viewport height in pixels (or logical units)
    float viewportHeight = 720.0f;
    /// near clipping plane distance
    float nearPlane = -1.0f;
    /// far clipping plane distance
    float farPlane = 1.0f;

    /// updates the camera viewport dimensions
    void setViewportSize(float width, float height)
    {
        viewportWidth = std::max(width, 1.0f);
        viewportHeight = std::max(height, 1.0f);
    }

    /// returns the orthographic projection matrix centered on the origin
    [[nodiscard]] Mat4 projectionMatrix() const
    {
        const float safeZoom = std::max(zoom, 0.0001f);
        const float halfW = (viewportWidth * 0.5f) / safeZoom;
        const float halfH = (viewportHeight * 0.5f) / safeZoom;
        return glm::ortho(-halfW, halfW, -halfH, halfH, nearPlane, farPlane);
    }

    /// returns the inverse camera transform matrix (translate + rotate around Z)
    [[nodiscard]] Mat4 viewMatrix() const
    {
        Mat4 view(1.0f);
        view = glm::rotate(view, -rotation, glm::vec3(0.0f, 0.0f, 1.0f));
        view = glm::translate(view, glm::vec3(-position.x, -position.y, 0.0f));
        return view;
    }

    /// returns the combined projection * view matrix
    [[nodiscard]] Mat4 viewProjectionMatrix() const
    {
        return projectionMatrix() * viewMatrix();
    }

    /// converts a viewport pixel position (origin top-left) to world coordinates
    [[nodiscard]] Vec2 screenToWorld(Vec2 screenPos) const
    {
        const float safeW = std::max(viewportWidth, 1.0f);
        const float safeH = std::max(viewportHeight, 1.0f);
        const float ndcX = (screenPos.x / safeW) * 2.0f - 1.0f;
        const float ndcY = 1.0f - (screenPos.y / safeH) * 2.0f;
        const Mat4 invVP = glm::inverse(viewProjectionMatrix());
        const Vec4 world = invVP * Vec4(ndcX, ndcY, 0.0f, 1.0f);
        return Vec2(world.x, world.y);
    }

    /// converts a world-space position to viewport pixel coordinates (origin top-left)
    [[nodiscard]] Vec2 worldToScreen(Vec2 worldPos) const
    {
        const Vec4 clip = viewProjectionMatrix() * Vec4(worldPos.x, worldPos.y, 0.0f, 1.0f);
        const float sx = (clip.x * 0.5f + 0.5f) * viewportWidth;
        const float sy = (1.0f - (clip.y * 0.5f + 0.5f)) * viewportHeight;
        return Vec2(sx, sy);
    }
};

} // namespace kaira::shared
