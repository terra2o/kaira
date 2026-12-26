// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/math.hpp>

#include <string>
#include <variant>

namespace kaira::shared
{

/// authored 2D sprite component describing visual appearance and layering
struct SpriteComponent
{
    std::string texturePath;             ///< project-relative texture path, or empty for a solid quad
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};  ///< tint or fill color (RGBA, linear 0..1)
    Vec2 size{1.0f, 1.0f};               ///< base world-space quad dimensions before entity scale
    int layer = 0;                       ///< draw order sorting layer (lower draws first)
    bool flipX = false;                  ///< mirror horizontally when true
    bool flipY = false;                  ///< mirror vertically when true
    bool visible = true;                 ///< whether the sprite is rendered
};

/// authored 2D orthographic camera component
struct Camera2DComponent
{
    float zoom = 1.0f;        ///< zoom factor (> 1 zooms in, < 1 zooms out)
    float nearPlane = -1.0f;  ///< near clipping plane distance
    float farPlane = 1.0f;    ///< far clipping plane distance
    bool primary = false;     ///< marks the active scene camera when true
};

/// supported geometric shapes for a 2D collider
enum class Collider2DShape
{
    Box,    ///< axis-aligned box in local entity space
    Circle, ///< circle in local entity space
};

/// authored 2D collider component describing shape and trigger behavior
struct Collider2DComponent
{
    Collider2DShape shape = Collider2DShape::Box; ///< collision shape type
    Vec2 offset{0.0f, 0.0f};                      ///< local offset from the entity transform origin
    Vec2 size{1.0f, 1.0f};                        ///< width and height when `shape` is `Box`
    float radius = 0.5f;                          ///< radius when `shape` is `Circle`
    bool isTrigger = false;                       ///< true for non-solid overlap/trigger volumes
};

/// authored Lua script component referencing a project-relative script file
struct ScriptComponent
{
    std::string scriptPath; ///< project-relative path to a `.lua` script file
};

/// tagged union of all authored optional components stored on a `shared::Entity`
using ComponentData = std::variant<SpriteComponent, Camera2DComponent, Collider2DComponent, ScriptComponent>;

} // namespace kaira::shared
