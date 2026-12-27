// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/camera2d.hpp>
#include <kaira/shared/math.hpp>
#include <kaira/shared/scene.hpp>

namespace kaira::runtime
{
class Engine;
}

/// active manipulation tool inside the 2D viewport
enum class ViewportTool {
    Select,
    Move,
    Rotate,
    Scale,
};

/// interactive gizmo handle identifier
enum class GizmoHandle {
    None,
    MoveX,
    MoveY,
    MoveXY,
    RotateRing,
    ScaleX,
    ScaleY,
    ScaleUniform,
};

/// snapshot captured when a gizmo drag starts
struct GizmoDragState {
    GizmoHandle handle = GizmoHandle::None;
    kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
    kaira::shared::Transform startTransform{};
    kaira::shared::Vec2 startWorldPos{0.0f, 0.0f};
    kaira::shared::Vec2 startEntityWorldPos{0.0f, 0.0f};
    kaira::shared::Vec2 startAxisX{1.0f, 0.0f};
    kaira::shared::Vec2 startAxisY{0.0f, 1.0f};
    kaira::shared::Mat3 invParentWorld{1.0f};
};

namespace ViewportTools
{

/// returns the gizmo handle under `worldPos`, or `GizmoHandle::None` if missed
GizmoHandle hitTest(ViewportTool tool,
                    const kaira::shared::Scene &scene,
                    kaira::shared::EntityId entityId,
                    const kaira::shared::Camera2D &camera,
                    const kaira::shared::Vec2 &worldPos);

/// initializes drag state for a newly grabbed gizmo handle
GizmoDragState beginDrag(GizmoHandle handle,
                         const kaira::shared::Scene &scene,
                         kaira::shared::EntityId entityId,
                         const kaira::shared::Vec2 &worldPos);

/// computes the updated local transform for the active drag
kaira::shared::Transform applyDrag(const GizmoDragState &drag,
                                   const kaira::shared::Vec2 &currentWorldPos,
                                   bool snap,
                                   bool uniformScale = false);

/// queues selection outline and active tool gizmo overlays onto `engine`
void drawSelectionAndGizmo(kaira::runtime::Engine &engine,
                           ViewportTool tool,
                           const kaira::shared::Scene &scene,
                           kaira::shared::EntityId entityId,
                           GizmoHandle hoveredHandle,
                           GizmoHandle activeHandle);

} // namespace ViewportTools
