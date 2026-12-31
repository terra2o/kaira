// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/math.hpp"
#include "kaira/shared/scene.hpp"

#include <entt.hpp>

namespace kaira::runtime
{

class RuntimeScene;

/// clamps a camera center position so the visible viewport stays within `[left, right]` and `[bottom, top]`
[[nodiscard]] shared::Vec2
clampCameraPosition(shared::Vec2 position, float viewportWidth, float viewportHeight, float zoom, float left, float right, float bottom, float top);

/// exponentially interpolates `current` toward `target` in a frame-rate-independent manner
[[nodiscard]] shared::Vec2 smoothFollowPosition(shared::Vec2 current, shared::Vec2 target, float speed, double deltaTime);

/// initializes runtime smooth-follow and shake state for a single `Camera2DComponent` entity
void initializeCamera(RuntimeScene &scene, entt::entity cameraEntity);

/// initializes runtime smooth-follow state for all `Camera2DComponent` instances in `scene`
void initializeCameras(RuntimeScene &scene);

/// advances smooth follow and screen shake state for all `Camera2DComponent` instances in `scene`
void updateCameras(RuntimeScene &scene, double deltaTime);

/// assigns the runtime follow target entity ID for `cameraEntity`; pass `kInvalidEntityId` to clear
bool setCameraFollowTarget(RuntimeScene &scene, entt::entity cameraEntity, shared::EntityId targetId, bool snap = false);

/// immediately snaps `cameraEntity`'s smoothed position to its current target (or own world transform)
bool snapCameraToTarget(RuntimeScene &scene, entt::entity cameraEntity);

/// toggles exponential position smoothing and sets its decay speed (1/s)
bool setCameraSmoothing(RuntimeScene &scene, entt::entity cameraEntity, bool enabled, float speed);

/// sets the world-space offset added to the follow target position
bool setCameraFollowOffset(RuntimeScene &scene, entt::entity cameraEntity, shared::Vec2 offset);

/// configures world-space bounds clamping for `cameraEntity`
bool setCameraLimits(RuntimeScene &scene, entt::entity cameraEntity, bool enabled, float left, float right, float bottom, float top);

/// adds trauma in `[0, 1]` to `cameraEntity`'s screen shake accumulator
bool addCameraTrauma(RuntimeScene &scene, entt::entity cameraEntity, float amount);

/// triggers a timed screen shake with explicit offset magnitude, duration, and optional rotation magnitude
bool triggerCameraShake(RuntimeScene &scene, entt::entity cameraEntity, float offsetMagnitude, float duration, float maxRotation = 0.0f);

/// clears active screen shake and trauma immediately on `cameraEntity`
bool stopCameraShake(RuntimeScene &scene, entt::entity cameraEntity);

} // namespace kaira::runtime
