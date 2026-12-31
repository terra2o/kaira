// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/camera2d_helpers.hpp"

#include "kaira/runtime/runtime_scene.hpp"

#include <algorithm>
#include <cmath>

namespace kaira::runtime
{

namespace
{

std::optional<shared::Vec2> resolveWorldPosition(const RuntimeScene &scene, entt::entity entity)
{
    if (entity == entt::null || !scene.registry().valid(entity)) {
        return std::nullopt;
    }
    if (const auto *world = scene.registry().try_get<WorldTransformComponent>(entity)) {
        return shared::Vec2(world->world[2][0], world->world[2][1]);
    }
    return std::nullopt;
}

std::optional<shared::Vec2> resolveTargetPosition(const RuntimeScene &scene, entt::entity cameraEntity, const Camera2DComponent &cam)
{
    if (cam.followTarget != shared::kInvalidEntityId) {
        const entt::entity targetEntity = scene.findEntity(cam.followTarget);
        if (const auto targetPos = resolveWorldPosition(scene, targetEntity)) {
            return *targetPos + cam.followOffset;
        }
    }
    return resolveWorldPosition(scene, cameraEntity);
}

void clearShakeState(Camera2DComponent &cam)
{
    cam.trauma = 0.0f;
    cam.shakeOffset = shared::Vec2{0.0f, 0.0f};
    cam.shakeRotation = 0.0f;
    cam.activeShakeOffset = -1.0f;
    cam.activeShakeRotation = -1.0f;
    cam.activeShakeDecay = -1.0f;
}

void updateCameraShake(Camera2DComponent &cam, double deltaTime)
{
    if (cam.trauma <= 0.0f) {
        return;
    }

    const float dt = static_cast<float>(std::max(0.0, deltaTime));
    const float decay = (cam.activeShakeDecay >= 0.0f) ? cam.activeShakeDecay : std::max(0.0f, cam.shakeDecay);
    cam.trauma = std::max(0.0f, cam.trauma - decay * dt);
    if (cam.trauma <= 0.0f) {
        clearShakeState(cam);
        return;
    }

    cam.shakeTime += dt;
    const float shake = cam.trauma * cam.trauma;
    const float maxOffset = (cam.activeShakeOffset >= 0.0f) ? cam.activeShakeOffset : std::max(0.0f, cam.shakeMaxOffset);
    const float maxRotation = (cam.activeShakeRotation >= 0.0f) ? cam.activeShakeRotation : std::max(0.0f, cam.shakeMaxRotation);

    // sum incommensurate sine waves for smooth non-repeating motion without RNG state
    const float t = cam.shakeTime;
    const float nx = 0.55f * std::sin(t * 47.3f) + 0.30f * std::sin(t * 89.7f + 1.3f) + 0.15f * std::sin(t * 131.1f + 2.7f);
    const float ny = 0.55f * std::sin(t * 53.1f + 0.7f) + 0.30f * std::sin(t * 97.3f + 2.1f) + 0.15f * std::sin(t * 139.9f + 4.1f);
    const float nr = 0.60f * std::sin(t * 41.7f + 1.9f) + 0.40f * std::sin(t * 79.3f + 3.4f);

    cam.shakeOffset = shared::Vec2{nx * maxOffset * shake, ny * maxOffset * shake};
    cam.shakeRotation = nr * maxRotation * shake;
}

float clampAxis(float value, float minLimit, float maxLimit, float halfExtent)
{
    const float lo = std::min(minLimit, maxLimit);
    const float hi = std::max(minLimit, maxLimit);
    const float innerMin = lo + halfExtent;
    const float innerMax = hi - halfExtent;
    if (innerMin > innerMax) {
        return (lo + hi) * 0.5f;
    }
    return std::clamp(value, innerMin, innerMax);
}

} // namespace

shared::Vec2 clampCameraPosition(shared::Vec2 position, float viewportWidth, float viewportHeight, float zoom, float left, float right, float bottom, float top)
{
    const float safeZoom = std::max(zoom, 0.0001f);
    const float halfW = (std::max(viewportWidth, 0.0f) * 0.5f) / safeZoom;
    const float halfH = (std::max(viewportHeight, 0.0f) * 0.5f) / safeZoom;
    return shared::Vec2{
        clampAxis(position.x, left, right, halfW),
        clampAxis(position.y, bottom, top, halfH),
    };
}

shared::Vec2 smoothFollowPosition(shared::Vec2 current, shared::Vec2 target, float speed, double deltaTime)
{
    if (speed <= 0.0f) {
        return target;
    }
    const double dt = std::max(0.0, deltaTime);
    const float factor = 1.0f - static_cast<float>(std::exp(-static_cast<double>(speed) * dt));
    return current + (target - current) * factor;
}

void initializeCamera(RuntimeScene &scene, entt::entity cameraEntity)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return;
    }
    if (const auto targetPos = resolveTargetPosition(scene, cameraEntity, *cam)) {
        cam->smoothedPosition = *targetPos;
        cam->hasSmoothedPosition = true;
    } else {
        cam->hasSmoothedPosition = false;
    }
    clearShakeState(*cam);
}

void initializeCameras(RuntimeScene &scene)
{
    auto view = scene.registry().view<Camera2DComponent>();
    for (const entt::entity entity : view) {
        initializeCamera(scene, entity);
    }
}

void updateCameras(RuntimeScene &scene, double deltaTime)
{
    auto view = scene.registry().view<Camera2DComponent>();
    for (const entt::entity entity : view) {
        auto &cam = view.get<Camera2DComponent>(entity);
        if (const auto targetPos = resolveTargetPosition(scene, entity, cam)) {
            if (!cam.positionSmoothingEnabled || !cam.hasSmoothedPosition) {
                cam.smoothedPosition = *targetPos;
                cam.hasSmoothedPosition = true;
            } else {
                cam.smoothedPosition = smoothFollowPosition(cam.smoothedPosition, *targetPos, cam.positionSmoothingSpeed, deltaTime);
            }
        }
        updateCameraShake(cam, deltaTime);
    }
}

bool setCameraFollowTarget(RuntimeScene &scene, entt::entity cameraEntity, shared::EntityId targetId, bool snap)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    cam->followTarget = targetId;
    if (snap) {
        return snapCameraToTarget(scene, cameraEntity);
    }
    return true;
}

bool snapCameraToTarget(RuntimeScene &scene, entt::entity cameraEntity)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    if (const auto targetPos = resolveTargetPosition(scene, cameraEntity, *cam)) {
        cam->smoothedPosition = *targetPos;
        cam->hasSmoothedPosition = true;
    }
    return true;
}

bool setCameraSmoothing(RuntimeScene &scene, entt::entity cameraEntity, bool enabled, float speed)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    cam->positionSmoothingEnabled = enabled;
    cam->positionSmoothingSpeed = std::max(0.0f, speed);
    if (enabled && !cam->hasSmoothedPosition) {
        if (const auto targetPos = resolveTargetPosition(scene, cameraEntity, *cam)) {
            cam->smoothedPosition = *targetPos;
            cam->hasSmoothedPosition = true;
        }
    }
    return true;
}

bool setCameraFollowOffset(RuntimeScene &scene, entt::entity cameraEntity, shared::Vec2 offset)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    cam->followOffset = offset;
    return true;
}

bool setCameraLimits(RuntimeScene &scene, entt::entity cameraEntity, bool enabled, float left, float right, float bottom, float top)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    cam->limitsEnabled = enabled;
    cam->limitLeft = left;
    cam->limitRight = right;
    cam->limitBottom = bottom;
    cam->limitTop = top;
    return true;
}

bool addCameraTrauma(RuntimeScene &scene, entt::entity cameraEntity, float amount)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    cam->trauma = std::clamp(cam->trauma + std::max(0.0f, amount), 0.0f, 1.0f);
    return true;
}

bool triggerCameraShake(RuntimeScene &scene, entt::entity cameraEntity, float offsetMagnitude, float duration, float maxRotation)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    if (duration <= 0.0f || (offsetMagnitude <= 0.0f && maxRotation <= 0.0f)) {
        clearShakeState(*cam);
        return true;
    }
    cam->trauma = 1.0f;
    cam->activeShakeOffset = std::max(0.0f, offsetMagnitude);
    cam->activeShakeRotation = std::max(0.0f, maxRotation);
    cam->activeShakeDecay = 1.0f / duration;
    return true;
}

bool stopCameraShake(RuntimeScene &scene, entt::entity cameraEntity)
{
    if (cameraEntity == entt::null || !scene.registry().valid(cameraEntity)) {
        return false;
    }
    auto *cam = scene.registry().try_get<Camera2DComponent>(cameraEntity);
    if (!cam) {
        return false;
    }
    clearShakeState(*cam);
    return true;
}

} // namespace kaira::runtime
