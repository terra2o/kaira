// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/camera2d_helpers.hpp"
#include "kaira/runtime/runtime_scene.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{

int gFailures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++gFailures;
    }
}

bool approxEqual(float a, float b, float eps = 1e-3f)
{
    return std::fabs(a - b) <= eps;
}

void testClampCameraPosition()
{
    // 200x100 viewport at zoom 1 -> half extents 100x50
    const auto inside = kaira::runtime::clampCameraPosition({0.0f, 0.0f}, 200.0f, 100.0f, 1.0f, -500.0f, 500.0f, -300.0f, 300.0f);
    check(approxEqual(inside.x, 0.0f) && approxEqual(inside.y, 0.0f), "inside bounds unchanged");

    const auto clampedEdge = kaira::runtime::clampCameraPosition({500.0f, -300.0f}, 200.0f, 100.0f, 1.0f, -500.0f, 500.0f, -300.0f, 300.0f);
    check(approxEqual(clampedEdge.x, 400.0f) && approxEqual(clampedEdge.y, -250.0f), "edges clamp accounting for half extents");

    // zoom 2 halves the visible extents to 50x25
    const auto clampedZoomed = kaira::runtime::clampCameraPosition({500.0f, -300.0f}, 200.0f, 100.0f, 2.0f, -500.0f, 500.0f, -300.0f, 300.0f);
    check(approxEqual(clampedZoomed.x, 450.0f) && approxEqual(clampedZoomed.y, -275.0f), "zoom adjusts half extents during clamping");

    // viewport wider/taller than bounds centers on midpoint
    const auto centered = kaira::runtime::clampCameraPosition({250.0f, -250.0f}, 400.0f, 300.0f, 1.0f, -50.0f, 150.0f, -40.0f, 60.0f);
    check(approxEqual(centered.x, 50.0f) && approxEqual(centered.y, 10.0f), "oversized viewport centers on bounds midpoint");
}

void testSmoothFollowPosition()
{
    const auto snapped = kaira::runtime::smoothFollowPosition({0.0f, 0.0f}, {100.0f, 50.0f}, 0.0f, 0.016);
    check(approxEqual(snapped.x, 100.0f) && approxEqual(snapped.y, 50.0f), "zero speed snaps immediately");

    // frame-rate independence: one 0.2s step matches two 0.1s steps
    const auto oneStep = kaira::runtime::smoothFollowPosition({0.0f, 0.0f}, {100.0f, 0.0f}, 5.0f, 0.2);
    const auto halfStep = kaira::runtime::smoothFollowPosition({0.0f, 0.0f}, {100.0f, 0.0f}, 5.0f, 0.1);
    const auto twoSteps = kaira::runtime::smoothFollowPosition(halfStep, {100.0f, 0.0f}, 5.0f, 0.1);
    check(approxEqual(oneStep.x, twoSteps.x, 1e-2f), "exponential smoothing is frame-rate independent");
    check(halfStep.x > 0.0f && halfStep.x < oneStep.x && oneStep.x < 100.0f, "smoothing converges monotonically");
}

void testFollowAndBoundsInScene()
{
    kaira::shared::Scene authored;
    auto &camEntityData = authored.createEntity("Camera");
    kaira::shared::Camera2DComponent camComp;
    camComp.primary = true;
    camComp.positionSmoothingEnabled = true;
    camComp.positionSmoothingSpeed = 10.0f;
    camComp.followOffset = {10.0f, -5.0f};
    camComp.limitsEnabled = true;
    camComp.limitLeft = -200.0f;
    camComp.limitRight = 200.0f;
    camComp.limitBottom = -150.0f;
    camComp.limitTop = 150.0f;
    camEntityData.setComponent(camComp);
    const kaira::shared::EntityId camId = camEntityData.id;

    auto &targetEntityData = authored.createEntity("Player");
    targetEntityData.transform.position = {100.0f, 50.0f};
    const kaira::shared::EntityId targetId = targetEntityData.id;

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(authored), "instantiate camera test scene");
    kaira::runtime::initializeCameras(scene);

    const entt::entity camEntity = scene.findEntity(camId);
    const entt::entity targetEntity = scene.findEntity(targetId);
    check(kaira::runtime::setCameraFollowTarget(scene, camEntity, targetId, false), "set follow target");

    kaira::runtime::updateCameras(scene, 0.05);
    const auto &midCam = scene.registry().get<kaira::runtime::Camera2DComponent>(camEntity);
    check(midCam.smoothedPosition.x > 0.0f && midCam.smoothedPosition.x < 110.0f, "smooth follow advances toward target + offset");

    check(kaira::runtime::snapCameraToTarget(scene, camEntity), "snap camera to target");
    check(approxEqual(midCam.smoothedPosition.x, 110.0f) && approxEqual(midCam.smoothedPosition.y, 45.0f), "snap sets exact target + offset");

    // move target far right to verify bounds clamping in buildPrimaryCamera
    scene.registry().get<kaira::runtime::TransformComponent>(targetEntity).local.position = {500.0f, 0.0f};
    scene.updateWorldTransforms();
    check(kaira::runtime::snapCameraToTarget(scene, camEntity), "snap to out-of-bounds target");
    const auto built = scene.buildPrimaryCamera(100.0f, 100.0f);
    check(built.has_value(), "buildPrimaryCamera returns value");
    if (built) {
        check(approxEqual(built->position.x, 150.0f), "buildPrimaryCamera clamps position inside right limit");
    }

    // clearing follow target falls back to camera entity transform
    check(kaira::runtime::setCameraFollowTarget(scene, camEntity, kaira::shared::kInvalidEntityId, true), "clear follow target and snap");
    check(approxEqual(midCam.smoothedPosition.x, 0.0f) && approxEqual(midCam.smoothedPosition.y, 0.0f), "fallback tracks camera entity transform");
}

void testAuthoredFollowTarget()
{
    kaira::shared::Scene authored;
    auto &player = authored.createEntity("Player");
    player.transform.position = {80.0f, -30.0f};
    const kaira::shared::EntityId playerId = player.id;

    auto &camEntityData = authored.createEntity("Camera");
    kaira::shared::Camera2DComponent camComp;
    camComp.primary = true;
    camComp.followTarget = playerId;
    camComp.followOffset = {5.0f, 10.0f};
    camEntityData.setComponent(camComp);

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(authored), "instantiate authored followTarget scene");
    kaira::runtime::initializeCameras(scene);

    const auto built = scene.buildPrimaryCamera(200.0f, 100.0f);
    check(built.has_value(), "buildPrimaryCamera returns value for authored followTarget");
    if (built) {
        check(approxEqual(built->position.x, 85.0f) && approxEqual(built->position.y, -20.0f), "authored followTarget and offset applied on instantiate");
    }
}

void testTraumaAndTimedShake()
{
    kaira::shared::Scene authored;
    auto &camEntityData = authored.createEntity("Camera");
    kaira::shared::Camera2DComponent camComp;
    camComp.primary = true;
    camComp.shakeMaxOffset = 12.0f;
    camComp.shakeMaxRotation = 0.04f;
    camComp.shakeDecay = 2.0f;
    camEntityData.setComponent(camComp);

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(authored), "instantiate shake test scene");
    kaira::runtime::initializeCameras(scene);

    const entt::entity camEntity = scene.findEntity(camEntityData.id);
    const auto &cam = scene.registry().get<kaira::runtime::Camera2DComponent>(camEntity);

    check(kaira::runtime::addCameraTrauma(scene, camEntity, 0.8f), "add trauma");
    check(kaira::runtime::addCameraTrauma(scene, camEntity, 0.8f), "add trauma clamps");
    check(approxEqual(cam.trauma, 1.0f), "trauma clamped to 1.0");

    kaira::runtime::updateCameras(scene, 0.1);
    check(cam.trauma > 0.0f && cam.trauma < 1.0f, "trauma decays during update");
    check(std::fabs(cam.shakeOffset.x) <= 12.0f && std::fabs(cam.shakeOffset.y) <= 12.0f, "shake offset bounded by shakeMaxOffset");
    check(std::fabs(cam.shakeRotation) <= 0.04f, "shake rotation bounded by shakeMaxRotation");

    kaira::runtime::updateCameras(scene, 1.0);
    check(approxEqual(cam.trauma, 0.0f), "trauma reaches zero");
    check(approxEqual(cam.shakeOffset.x, 0.0f) && approxEqual(cam.shakeOffset.y, 0.0f) && approxEqual(cam.shakeRotation, 0.0f),
          "shake resets offset and rotation to zero");

    check(kaira::runtime::triggerCameraShake(scene, camEntity, 20.0f, 0.25f, 0.1f), "trigger timed shake");
    kaira::runtime::updateCameras(scene, 0.05);
    check(cam.trauma > 0.0f && cam.activeShakeOffset == 20.0f, "timed shake uses temporary override");
    check(kaira::runtime::stopCameraShake(scene, camEntity), "stopCameraShake");
    check(approxEqual(cam.trauma, 0.0f) && cam.activeShakeOffset < 0.0f, "stopCameraShake clears trauma and overrides");
    check(approxEqual(cam.shakeMaxOffset, 12.0f), "authored shakeMaxOffset preserved");
}

} // namespace

int main()
{
    testClampCameraPosition();
    testSmoothFollowPosition();
    testFollowAndBoundsInScene();
    testAuthoredFollowTarget();
    testTraumaAndTimedShake();
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
