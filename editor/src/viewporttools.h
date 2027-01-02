// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/camera2d.hpp>
#include <kaira/shared/math.hpp>
#include <kaira/shared/scene.hpp>

#include <utility>
#include <vector>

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
    kaira::shared::Transform2D startTransform{};
    kaira::shared::Vec2 startWorldPos{0.0f, 0.0f};
    kaira::shared::Vec2 startEntityWorldPos{0.0f, 0.0f};
    kaira::shared::Vec2 startAxisX{1.0f, 0.0f};
    kaira::shared::Vec2 startAxisY{0.0f, 1.0f};
    kaira::shared::Mat3 invParentWorld{1.0f};
};

/// per-entity snapshot captured when a multi-entity gizmo drag starts
struct EntityDragEntry {
    kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
    kaira::shared::Transform2D startTransform{};
    kaira::shared::Vec2 startEntityWorldPos{0.0f, 0.0f};
    kaira::shared::Vec2 startAxisX{1.0f, 0.0f};
    kaira::shared::Vec2 startAxisY{0.0f, 1.0f};
    kaira::shared::Mat3 invParentWorld{1.0f};
};

/// snapshot captured when a single or multi-entity gizmo drag starts
struct MultiGizmoDragState {
    GizmoHandle handle = GizmoHandle::None;
    kaira::shared::Vec2 startWorldPos{0.0f, 0.0f};
    kaira::shared::Vec2 pivotWorldPos{0.0f, 0.0f};
    std::vector<EntityDragEntry> entries;
};

namespace ViewportTools
{

/// returns the gizmo handle under `worldPos`, or `GizmoHandle::None` if missed
GizmoHandle hitTest(ViewportTool tool,
                    const kaira::shared::Scene &scene,
                    kaira::shared::EntityId entityId,
                    const kaira::shared::Camera2D &camera,
                    const kaira::shared::Vec2 &worldPos);

/// returns the gizmo handle under `worldPos` for a multi-entity selection
GizmoHandle hitTest(ViewportTool tool,
                    const kaira::shared::Scene &scene,
                    const std::vector<kaira::shared::EntityId> &entityIds,
                    const kaira::shared::Camera2D &camera,
                    const kaira::shared::Vec2 &worldPos);

/// initializes drag state for a newly grabbed gizmo handle
GizmoDragState beginDrag(GizmoHandle handle, const kaira::shared::Scene &scene, kaira::shared::EntityId entityId, const kaira::shared::Vec2 &worldPos);

/// initializes multi-entity drag state, filtering out descendants whose ancestor is also selected
MultiGizmoDragState beginMultiDrag(GizmoHandle handle,
                                   const kaira::shared::Scene &scene,
                                   const std::vector<kaira::shared::EntityId> &entityIds,
                                   const kaira::shared::Vec2 &worldPos);

/// computes the updated local transform for the active drag
kaira::shared::Transform2D applyDrag(const GizmoDragState &drag, const kaira::shared::Vec2 &currentWorldPos, bool snap, bool uniformScale = false);

/// computes updated local transforms for all entities in a multi-entity drag
std::vector<std::pair<kaira::shared::EntityId, kaira::shared::Transform2D>>
applyMultiDrag(const MultiGizmoDragState &drag, const kaira::shared::Vec2 &currentWorldPos, bool snap, bool uniformScale = false);

/// queues selection outline and active tool gizmo overlays onto `engine`
void drawSelectionAndGizmo(kaira::runtime::Engine &engine,
                           ViewportTool tool,
                           const kaira::shared::Scene &scene,
                           kaira::shared::EntityId entityId,
                           GizmoHandle hoveredHandle,
                           GizmoHandle activeHandle);

/// queues selection outlines for all selected entities and a shared tool gizmo onto `engine`
void drawSelectionAndGizmo(kaira::runtime::Engine &engine,
                           ViewportTool tool,
                           const kaira::shared::Scene &scene,
                           const std::vector<kaira::shared::EntityId> &entityIds,
                           GizmoHandle hoveredHandle,
                           GizmoHandle activeHandle);

/// draws a world-space marquee selection rectangle outline onto `engine`
void drawMarqueeRect(kaira::runtime::Engine &engine, const kaira::shared::Vec2 &worldA, const kaira::shared::Vec2 &worldB);

/// returns the topmost entity under `worldPos`, or `kInvalidEntityId` when nothing is hit
kaira::shared::EntityId pickEntityAt(const kaira::shared::Scene &scene, const kaira::shared::Camera2D &camera, const kaira::shared::Vec2 &worldPos);

/// returns entities whose sprite/collider bounding box or origin intersects the world-space rectangle
std::vector<kaira::shared::EntityId>
pickEntitiesInRect(const kaira::shared::Scene &scene, const kaira::shared::Vec2 &worldA, const kaira::shared::Vec2 &worldB);

} // namespace ViewportTools
