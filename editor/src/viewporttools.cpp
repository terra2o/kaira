// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "viewporttools.h"
#include "selectionutils.h"

#include <kaira/runtime/engine.hpp>
#include <kaira/runtime/lighting2d.hpp>

#include <algorithm>
#include <cmath>

namespace
{

constexpr float kAxisLengthPx = 72.0f;
constexpr float kCenterHalfSizePx = 10.0f;
constexpr float kHandleTipSizePx = 10.0f;
constexpr float kRotateRadiusPx = 64.0f;
constexpr float kHitTolerancePx = 12.0f;
constexpr float kMoveSnapStep = 10.0f;
constexpr float kScaleSnapStep = 0.1f;
constexpr float kRotateSnapStep = 3.14159265358979323846f / 12.0f; // 15 degrees
constexpr float kMinAbsScale = 0.01f;

const kaira::shared::Vec4 kColorSelection{0.26f, 0.65f, 1.0f, 0.9f};
const kaira::shared::Vec4 kColorSelectionPrimary{0.42f, 0.80f, 1.0f, 1.0f};
const kaira::shared::Vec4 kColorMarquee{0.26f, 0.65f, 1.0f, 0.9f};
const kaira::shared::Vec4 kColorX{0.92f, 0.25f, 0.25f, 1.0f};
const kaira::shared::Vec4 kColorY{0.25f, 0.85f, 0.35f, 1.0f};
const kaira::shared::Vec4 kColorXY{0.95f, 0.82f, 0.2f, 0.85f};
const kaira::shared::Vec4 kColorRotate{0.95f, 0.78f, 0.2f, 0.95f};
const kaira::shared::Vec4 kColorHighlight{1.0f, 1.0f, 0.55f, 1.0f};
const kaira::shared::Vec4 kColorParticleGizmo{1.0f, 0.65f, 0.2f, 0.85f};
const kaira::shared::Vec4 kColorParticleCone{0.4f, 0.85f, 1.0f, 0.65f};
const kaira::shared::Vec4 kColorOccluderGizmo{0.92f, 0.35f, 0.85f, 0.9f};
const kaira::shared::Vec4 kColorCameraLimitsGizmo{0.30f, 0.85f, 0.95f, 0.85f};
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

float screenUnit(const kaira::shared::Camera2D &camera)
{
    return 1.0f / std::max(camera.zoom, 0.0001f);
}

kaira::shared::Vec2 transformPoint(const kaira::shared::Mat3 &mat, const kaira::shared::Vec2 &p)
{
    return {
        mat[0][0] * p.x + mat[1][0] * p.y + mat[2][0],
        mat[0][1] * p.x + mat[1][1] * p.y + mat[2][1],
    };
}

kaira::shared::Vec2 normalizeOr(const kaira::shared::Vec2 &v, const kaira::shared::Vec2 &fallback)
{
    const float len = std::hypot(v.x, v.y);
    if (len < 1e-5f) {
        return fallback;
    }
    return {v.x / len, v.y / len};
}

float distanceToSegment(const kaira::shared::Vec2 &p, const kaira::shared::Vec2 &a, const kaira::shared::Vec2 &b)
{
    const kaira::shared::Vec2 ab = b - a;
    const float lenSq = ab.x * ab.x + ab.y * ab.y;
    if (lenSq < 1e-6f) {
        return std::hypot(p.x - a.x, p.y - a.y);
    }
    const float t = std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lenSq, 0.0f, 1.0f);
    const kaira::shared::Vec2 proj = a + ab * t;
    return std::hypot(p.x - proj.x, p.y - proj.y);
}

float snapValue(float value, float step)
{
    return std::round(value / step) * step;
}

float finalizeScale(float value, bool snap)
{
    if (snap) {
        value = snapValue(value, kScaleSnapStep);
    }
    if (std::abs(value) < kMinAbsScale) {
        return (value < 0.0f) ? -kMinAbsScale : kMinAbsScale;
    }
    return value;
}

float wrapAngle(float radians)
{
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kTwoPi = 2.0f * kPi;
    while (radians > kPi) {
        radians -= kTwoPi;
    }
    while (radians < -kPi) {
        radians += kTwoPi;
    }
    return radians;
}

kaira::shared::Vec4 handleColor(GizmoHandle handle, GizmoHandle hovered, GizmoHandle active, const kaira::shared::Vec4 &base)
{
    if (handle == active || handle == hovered) {
        return kColorHighlight;
    }
    return base;
}

float handleThickness(GizmoHandle handle, GizmoHandle hovered, GizmoHandle active, float unit)
{
    return (handle == active || handle == hovered) ? (3.5f * unit) : (2.5f * unit);
}

void drawBoxOutline(kaira::runtime::Engine &engine,
                    const kaira::shared::Mat3 &world,
                    const kaira::shared::Vec2 &offset,
                    const kaira::shared::Vec2 &size,
                    float thickness,
                    const kaira::shared::Vec4 &color)
{
    const float hw = size.x * 0.5f;
    const float hh = size.y * 0.5f;
    const kaira::shared::Vec2 c0 = transformPoint(world, {offset.x - hw, offset.y - hh});
    const kaira::shared::Vec2 c1 = transformPoint(world, {offset.x + hw, offset.y - hh});
    const kaira::shared::Vec2 c2 = transformPoint(world, {offset.x + hw, offset.y + hh});
    const kaira::shared::Vec2 c3 = transformPoint(world, {offset.x - hw, offset.y + hh});
    engine.addOverlayLine(c0, c1, thickness, color);
    engine.addOverlayLine(c1, c2, thickness, color);
    engine.addOverlayLine(c2, c3, thickness, color);
    engine.addOverlayLine(c3, c0, thickness, color);
}

void drawArrowHead(kaira::runtime::Engine &engine,
                   const kaira::shared::Vec2 &tip,
                   const kaira::shared::Vec2 &dir,
                   float size,
                   float thickness,
                   const kaira::shared::Vec4 &color)
{
    const kaira::shared::Vec2 perp{-dir.y, dir.x};
    const kaira::shared::Vec2 left = tip - dir * size + perp * (size * 0.5f);
    const kaira::shared::Vec2 right = tip - dir * size - perp * (size * 0.5f);
    engine.addOverlayLine(tip, left, thickness, color);
    engine.addOverlayLine(tip, right, thickness, color);
}

void drawMoveGizmo(kaira::runtime::Engine &engine, const kaira::shared::Vec2 &origin, float unit, GizmoHandle hovered, GizmoHandle active)
{
    const float axisLen = kAxisLengthPx * unit;
    const float centerSize = kCenterHalfSizePx * 2.0f * unit;
    const float headSize = kHandleTipSizePx * unit;

    const kaira::shared::Vec2 tipX{origin.x + axisLen, origin.y};
    const kaira::shared::Vec2 tipY{origin.x, origin.y + axisLen};

    const auto colX = handleColor(GizmoHandle::MoveX, hovered, active, kColorX);
    const auto colY = handleColor(GizmoHandle::MoveY, hovered, active, kColorY);
    const auto colXY = handleColor(GizmoHandle::MoveXY, hovered, active, kColorXY);

    const float thickX = handleThickness(GizmoHandle::MoveX, hovered, active, unit);
    const float thickY = handleThickness(GizmoHandle::MoveY, hovered, active, unit);

    engine.addOverlayLine(origin, tipX, thickX, colX);
    drawArrowHead(engine, tipX, {1.0f, 0.0f}, headSize, thickX, colX);

    engine.addOverlayLine(origin, tipY, thickY, colY);
    drawArrowHead(engine, tipY, {0.0f, 1.0f}, headSize, thickY, colY);

    engine.addOverlayQuad(origin, {centerSize, centerSize}, 0.0f, colXY);
}

void drawRotateGizmo(kaira::runtime::Engine &engine, const kaira::shared::Vec2 &origin, float unit, GizmoHandle hovered, GizmoHandle active)
{
    const float radius = kRotateRadiusPx * unit;
    const auto col = handleColor(GizmoHandle::RotateRing, hovered, active, kColorRotate);
    const float thick = handleThickness(GizmoHandle::RotateRing, hovered, active, unit);
    engine.addOverlayCircleOutline(origin, radius, thick, col, 64);
}

void drawScaleGizmo(kaira::runtime::Engine &engine,
                    const kaira::shared::Vec2 &origin,
                    const kaira::shared::Vec2 &axisX,
                    const kaira::shared::Vec2 &axisY,
                    float unit,
                    GizmoHandle hovered,
                    GizmoHandle active)
{
    const float axisLen = kAxisLengthPx * unit;
    const float centerSize = kCenterHalfSizePx * 2.0f * unit;
    const float tipSize = kHandleTipSizePx * unit;

    const kaira::shared::Vec2 tipX = origin + axisX * axisLen;
    const kaira::shared::Vec2 tipY = origin + axisY * axisLen;
    const float rotX = std::atan2(axisX.y, axisX.x);
    const float rotY = std::atan2(axisY.y, axisY.x);

    const auto colX = handleColor(GizmoHandle::ScaleX, hovered, active, kColorX);
    const auto colY = handleColor(GizmoHandle::ScaleY, hovered, active, kColorY);
    const auto colU = handleColor(GizmoHandle::ScaleUniform, hovered, active, kColorXY);

    const float thickX = handleThickness(GizmoHandle::ScaleX, hovered, active, unit);
    const float thickY = handleThickness(GizmoHandle::ScaleY, hovered, active, unit);

    engine.addOverlayLine(origin, tipX, thickX, colX);
    engine.addOverlayQuad(tipX, {tipSize, tipSize}, rotX, colX);

    engine.addOverlayLine(origin, tipY, thickY, colY);
    engine.addOverlayQuad(tipY, {tipSize, tipSize}, rotY, colY);

    engine.addOverlayQuad(origin, {centerSize, centerSize}, rotX, colU);
}

bool computeGizmoFrame(const kaira::shared::Scene &scene,
                       const std::vector<kaira::shared::EntityId> &entityIds,
                       kaira::shared::Vec2 &outOrigin,
                       kaira::shared::Vec2 &outAxisX,
                       kaira::shared::Vec2 &outAxisY)
{
    const auto topLevel = SelectionUtils::filterTopLevelEntities(scene, entityIds);
    if (topLevel.empty()) {
        return false;
    }

    if (topLevel.size() == 1) {
        const kaira::shared::Mat3 world = scene.worldMatrix(topLevel.front());
        outOrigin = {world[2][0], world[2][1]};
        outAxisX = normalizeOr({world[0][0], world[0][1]}, {1.0f, 0.0f});
        outAxisY = normalizeOr({world[1][0], world[1][1]}, {0.0f, 1.0f});
        return true;
    }

    kaira::shared::Vec2 sum{0.0f, 0.0f};
    std::size_t count = 0;
    for (const auto id : topLevel) {
        const kaira::shared::Mat3 world = scene.worldMatrix(id);
        sum.x += world[2][0];
        sum.y += world[2][1];
        ++count;
    }
    if (count == 0) {
        return false;
    }
    outOrigin = {sum.x / static_cast<float>(count), sum.y / static_cast<float>(count)};
    // use world axes when dragging multiple entities with potentially distinct rotations
    outAxisX = {1.0f, 0.0f};
    outAxisY = {0.0f, 1.0f};
    return true;
}

struct EntityPickShape {
    enum class Kind {
        Point,
        Box,
        Circle,
    };

    Kind kind = Kind::Point;
    kaira::shared::Vec2 offset{0.0f, 0.0f};
    kaira::shared::Vec2 size{0.0f, 0.0f};
    float radius = 0.0f;
};

EntityPickShape entityPickShape(const kaira::shared::Entity &entity)
{
    if (const auto *sprite = entity.getComponent<kaira::shared::SpriteComponent>()) {
        return {EntityPickShape::Kind::Box, {0.0f, 0.0f}, sprite->size, 0.0f};
    }
    if (const auto *collider = entity.getComponent<kaira::shared::Collider2DComponent>()) {
        if (collider->shape == kaira::shared::Collider2DShape::Box) {
            return {EntityPickShape::Kind::Box, collider->offset, collider->size, 0.0f};
        }
        return {EntityPickShape::Kind::Circle, collider->offset, {0.0f, 0.0f}, collider->radius};
    }
    return {};
}

void drawEntitySelectionOverlay(kaira::runtime::Engine &engine,
                                const kaira::shared::Scene &scene,
                                kaira::shared::EntityId entityId,
                                float unit,
                                const kaira::shared::Vec4 &selectionColor)
{
    const auto *entity = scene.findEntity(entityId);
    if (entity == nullptr) {
        return;
    }

    const kaira::shared::Mat3 world = scene.worldMatrix(entityId);
    const kaira::shared::Vec2 origin{world[2][0], world[2][1]};

    const EntityPickShape shape = entityPickShape(*entity);
    if (shape.kind == EntityPickShape::Kind::Box) {
        drawBoxOutline(engine, world, shape.offset, shape.size, 1.5f * unit, selectionColor);
    } else if (shape.kind == EntityPickShape::Kind::Circle) {
        const kaira::shared::Vec2 center = transformPoint(world, shape.offset);
        const float radius = shape.radius * std::hypot(world[0][0], world[0][1]);
        engine.addOverlayCircleOutline(center, radius, 1.5f * unit, selectionColor, 48);
    } else if (!entity->hasComponent<kaira::shared::ParticleEmitter2DComponent>() && !entity->hasComponent<kaira::shared::PointLight2DComponent>()
               && !entity->hasComponent<kaira::shared::DirectionalLight2DComponent>() && !entity->hasComponent<kaira::shared::LightOccluder2DComponent>()) {
        const float cross = 8.0f * unit;
        engine.addOverlayLine({origin.x - cross, origin.y}, {origin.x + cross, origin.y}, 1.5f * unit, selectionColor);
        engine.addOverlayLine({origin.x, origin.y - cross}, {origin.x, origin.y + cross}, 1.5f * unit, selectionColor);
    }

    if (const auto *camera = entity->getComponent<kaira::shared::Camera2DComponent>(); camera != nullptr && camera->limitsEnabled) {
        const float left = std::min(camera->limitLeft, camera->limitRight);
        const float right = std::max(camera->limitLeft, camera->limitRight);
        const float bottom = std::min(camera->limitBottom, camera->limitTop);
        const float top = std::max(camera->limitBottom, camera->limitTop);
        const float thickness = 1.6f * unit;
        engine.addOverlayLine({left, bottom}, {right, bottom}, thickness, kColorCameraLimitsGizmo);
        engine.addOverlayLine({right, bottom}, {right, top}, thickness, kColorCameraLimitsGizmo);
        engine.addOverlayLine({right, top}, {left, top}, thickness, kColorCameraLimitsGizmo);
        engine.addOverlayLine({left, top}, {left, bottom}, thickness, kColorCameraLimitsGizmo);
    }

    if (const auto *pointLight = entity->getComponent<kaira::shared::PointLight2DComponent>()) {
        const kaira::shared::Vec4 outerColor{pointLight->color.x, pointLight->color.y, pointLight->color.z, 0.85f};
        const kaira::shared::Vec4 innerColor{pointLight->color.x, pointLight->color.y, pointLight->color.z, 0.45f};
        engine.addOverlayCircleOutline(origin, pointLight->radius, 1.5f * unit, outerColor, 64);
        engine.addOverlayCircleOutline(origin, pointLight->radius * 0.5f, 1.0f * unit, innerColor, 48);
        const float cross = 7.0f * unit;
        engine.addOverlayLine({origin.x - cross, origin.y}, {origin.x + cross, origin.y}, 1.8f * unit, outerColor);
        engine.addOverlayLine({origin.x, origin.y - cross}, {origin.x, origin.y + cross}, 1.8f * unit, outerColor);
    }

    if (const auto *dirLight = entity->getComponent<kaira::shared::DirectionalLight2DComponent>()) {
        const kaira::shared::Vec4 color{dirLight->color.x, dirLight->color.y, dirLight->color.z, 0.9f};
        const float r = 10.0f * unit;
        engine.addOverlayCircleOutline(origin, r, 1.6f * unit, color, 24);
        for (int i = 0; i < 8; ++i) {
            const float angle = static_cast<float>(i) * (3.14159265358979323846f * 0.25f);
            const kaira::shared::Vec2 dir{std::cos(angle), std::sin(angle)};
            engine.addOverlayLine(origin + dir * (r + 4.0f * unit), origin + dir * (r + 14.0f * unit), 1.4f * unit, color);
        }
    }

    if (const auto *occluder = entity->getComponent<kaira::shared::LightOccluder2DComponent>()) {
        if (occluder->shape == kaira::shared::LightOccluder2DShape::Box) {
            drawBoxOutline(engine, world, occluder->offset, occluder->size, 1.8f * unit, kColorOccluderGizmo);
        } else if (occluder->shape == kaira::shared::LightOccluder2DShape::Circle) {
            const kaira::shared::Vec2 center = transformPoint(world, occluder->offset);
            const float scale = std::hypot(world[0][0], world[0][1]);
            engine.addOverlayCircleOutline(center, occluder->radius * scale, 1.8f * unit, kColorOccluderGizmo, 48);
        } else if (occluder->polygon.size() >= 2) {
            const std::size_t edgeCount = occluder->closed ? occluder->polygon.size() : (occluder->polygon.size() - 1);
            for (std::size_t i = 0; i < edgeCount; ++i) {
                const kaira::shared::Vec2 a = transformPoint(world, occluder->offset + occluder->polygon[i]);
                const kaira::shared::Vec2 b = transformPoint(world, occluder->offset + occluder->polygon[(i + 1) % occluder->polygon.size()]);
                engine.addOverlayLine(a, b, 1.8f * unit, kColorOccluderGizmo);
            }
        }
    }

    if (const auto *tilemap = entity->getComponent<kaira::shared::TilemapComponent>(); tilemap != nullptr && !tilemap->mapPath.empty()) {
        const auto handle = engine.resources().loadTilemap(tilemap->mapPath);
        if (const auto *res = engine.resources().getTilemap(handle)) {
            std::vector<std::vector<kaira::runtime::ShadowEdge2D>> groups;
            kaira::runtime::extractTilemapOccluderEdgeGroups(res->data, tilemap->pixelsPerUnit, world, groups);
            for (const auto &edges : groups) {
                for (const auto &edge : edges) {
                    engine.addOverlayLine(edge.a, edge.b, 1.6f * unit, kColorOccluderGizmo);
                }
            }
        }
    }

    if (const auto *emitter = entity->getComponent<kaira::shared::ParticleEmitter2DComponent>()) {
        const kaira::shared::Vec2 spawnCenter = transformPoint(world, emitter->spawnOffset);
        if (emitter->spawnArea.x > 0.0f || emitter->spawnArea.y > 0.0f) {
            drawBoxOutline(engine, world, emitter->spawnOffset, emitter->spawnArea, 1.5f * unit, kColorParticleGizmo);
        } else {
            const float cross = 7.0f * unit;
            engine.addOverlayLine({spawnCenter.x - cross, spawnCenter.y}, {spawnCenter.x + cross, spawnCenter.y}, 1.5f * unit, kColorParticleGizmo);
            engine.addOverlayLine({spawnCenter.x, spawnCenter.y - cross}, {spawnCenter.x, spawnCenter.y + cross}, 1.5f * unit, kColorParticleGizmo);
        }

        const float worldRot = std::atan2(world[0][1], world[0][0]);
        const float dirRad = worldRot + emitter->directionAngle * kDegToRad;
        const float avgSpeed = std::max(0.0f, (emitter->speedMin + emitter->speedMax) * 0.5f);
        const float coneLen = std::clamp(avgSpeed * 0.5f, 0.75f, 3.0f);

        const kaira::shared::Vec2 tip{spawnCenter.x + std::cos(dirRad) * coneLen, spawnCenter.y + std::sin(dirRad) * coneLen};
        engine.addOverlayLine(spawnCenter, tip, 1.8f * unit, kColorParticleGizmo);

        // arrowhead wings on the direction vector
        const float headLen = 0.2f * coneLen;
        const float wingOffset = 25.0f * kDegToRad;
        const kaira::shared::Vec2 leftWing{tip.x - std::cos(dirRad - wingOffset) * headLen, tip.y - std::sin(dirRad - wingOffset) * headLen};
        const kaira::shared::Vec2 rightWing{tip.x - std::cos(dirRad + wingOffset) * headLen, tip.y - std::sin(dirRad + wingOffset) * headLen};
        engine.addOverlayLine(tip, leftWing, 1.5f * unit, kColorParticleGizmo);
        engine.addOverlayLine(tip, rightWing, 1.5f * unit, kColorParticleGizmo);

        if (emitter->spreadAngle >= 359.0f) {
            engine.addOverlayCircleOutline(spawnCenter, coneLen, 1.2f * unit, kColorParticleCone, 48);
        } else if (emitter->spreadAngle > 0.5f) {
            const float halfSpreadRad = (emitter->spreadAngle * 0.5f) * kDegToRad;
            const kaira::shared::Vec2 leftEnd{spawnCenter.x + std::cos(dirRad + halfSpreadRad) * coneLen,
                                              spawnCenter.y + std::sin(dirRad + halfSpreadRad) * coneLen};
            const kaira::shared::Vec2 rightEnd{spawnCenter.x + std::cos(dirRad - halfSpreadRad) * coneLen,
                                               spawnCenter.y + std::sin(dirRad - halfSpreadRad) * coneLen};
            engine.addOverlayLine(spawnCenter, leftEnd, 1.2f * unit, kColorParticleCone);
            engine.addOverlayLine(spawnCenter, rightEnd, 1.2f * unit, kColorParticleCone);
        }
    }
}

void computeEntityWorldAabb(const kaira::shared::Scene &scene, const kaira::shared::Entity &entity, kaira::shared::Vec2 &outMin, kaira::shared::Vec2 &outMax)
{
    const kaira::shared::Mat3 world = scene.worldMatrix(entity.id);
    const auto expandBox = [&world, &outMin, &outMax](const kaira::shared::Vec2 &offset, const kaira::shared::Vec2 &size) {
        const float hw = std::abs(size.x) * 0.5f;
        const float hh = std::abs(size.y) * 0.5f;
        const kaira::shared::Vec2 corners[4]{
            transformPoint(world, {offset.x - hw, offset.y - hh}),
            transformPoint(world, {offset.x + hw, offset.y - hh}),
            transformPoint(world, {offset.x + hw, offset.y + hh}),
            transformPoint(world, {offset.x - hw, offset.y + hh}),
        };
        outMin = corners[0];
        outMax = corners[0];
        for (int i = 1; i < 4; ++i) {
            outMin.x = std::min(outMin.x, corners[i].x);
            outMin.y = std::min(outMin.y, corners[i].y);
            outMax.x = std::max(outMax.x, corners[i].x);
            outMax.y = std::max(outMax.y, corners[i].y);
        }
    };

    const EntityPickShape shape = entityPickShape(entity);
    if (shape.kind == EntityPickShape::Kind::Box) {
        expandBox(shape.offset, shape.size);
        return;
    }
    if (shape.kind == EntityPickShape::Kind::Circle) {
        const kaira::shared::Vec2 center = transformPoint(world, shape.offset);
        const float radius = shape.radius * std::max(std::hypot(world[0][0], world[0][1]), std::hypot(world[1][0], world[1][1]));
        outMin = {center.x - radius, center.y - radius};
        outMax = {center.x + radius, center.y + radius};
        return;
    }

    const kaira::shared::Vec2 origin{world[2][0], world[2][1]};
    outMin = origin;
    outMax = origin;
}

float finalizeScaleRatio(float ratio, bool snap)
{
    if (snap) {
        ratio = snapValue(ratio, kScaleSnapStep);
    }
    if (std::abs(ratio) < kMinAbsScale) {
        return (ratio < 0.0f) ? -kMinAbsScale : kMinAbsScale;
    }
    return ratio;
}

float projectWorldScaleRatio(const kaira::shared::Vec2 &axis, float ratioX, float ratioY)
{
    const float mag = std::hypot(axis.x * ratioX, axis.y * ratioY);
    const bool negative = (std::abs(ratioX - ratioY) <= 1e-6f) ? (ratioX < 0.0f) : ((std::abs(axis.x) >= std::abs(axis.y) ? ratioX : ratioY) < 0.0f);
    return negative ? -mag : mag;
}

} // namespace

namespace ViewportTools
{

GizmoHandle hitTest(ViewportTool tool,
                    const kaira::shared::Scene &scene,
                    kaira::shared::EntityId entityId,
                    const kaira::shared::Camera2D &camera,
                    const kaira::shared::Vec2 &worldPos)
{
    if (entityId == kaira::shared::kInvalidEntityId) {
        return GizmoHandle::None;
    }
    return hitTest(tool, scene, std::vector<kaira::shared::EntityId>{entityId}, camera, worldPos);
}

GizmoHandle hitTest(ViewportTool tool,
                    const kaira::shared::Scene &scene,
                    const std::vector<kaira::shared::EntityId> &entityIds,
                    const kaira::shared::Camera2D &camera,
                    const kaira::shared::Vec2 &worldPos)
{
    if (tool == ViewportTool::Select || entityIds.empty()) {
        return GizmoHandle::None;
    }

    kaira::shared::Vec2 origin{0.0f, 0.0f};
    kaira::shared::Vec2 axisX{1.0f, 0.0f};
    kaira::shared::Vec2 axisY{0.0f, 1.0f};
    if (!computeGizmoFrame(scene, entityIds, origin, axisX, axisY)) {
        return GizmoHandle::None;
    }

    const float unit = screenUnit(camera);
    const float axisLen = kAxisLengthPx * unit;
    const float centerHalf = kCenterHalfSizePx * unit;
    const float hitTol = kHitTolerancePx * unit;

    if (tool == ViewportTool::Move) {
        if (std::abs(worldPos.x - origin.x) <= centerHalf && std::abs(worldPos.y - origin.y) <= centerHalf) {
            return GizmoHandle::MoveXY;
        }
        const float distX = distanceToSegment(worldPos, origin, {origin.x + axisLen, origin.y});
        const float distY = distanceToSegment(worldPos, origin, {origin.x, origin.y + axisLen});
        if (distX <= hitTol && distX <= distY) {
            return GizmoHandle::MoveX;
        }
        if (distY <= hitTol) {
            return GizmoHandle::MoveY;
        }
        return GizmoHandle::None;
    }

    if (tool == ViewportTool::Rotate) {
        const float radius = kRotateRadiusPx * unit;
        const float dist = std::hypot(worldPos.x - origin.x, worldPos.y - origin.y);
        return (std::abs(dist - radius) <= hitTol) ? GizmoHandle::RotateRing : GizmoHandle::None;
    }

    if (tool == ViewportTool::Scale) {
        if (std::hypot(worldPos.x - origin.x, worldPos.y - origin.y) <= centerHalf * 1.4f) {
            return GizmoHandle::ScaleUniform;
        }
        const float distX = distanceToSegment(worldPos, origin, origin + axisX * axisLen);
        const float distY = distanceToSegment(worldPos, origin, origin + axisY * axisLen);
        if (distX <= hitTol && distX <= distY) {
            return GizmoHandle::ScaleX;
        }
        if (distY <= hitTol) {
            return GizmoHandle::ScaleY;
        }
        return GizmoHandle::None;
    }

    return GizmoHandle::None;
}

GizmoDragState beginDrag(GizmoHandle handle, const kaira::shared::Scene &scene, kaira::shared::EntityId entityId, const kaira::shared::Vec2 &worldPos)
{
    GizmoDragState state{};
    const auto *entity = scene.findEntity(entityId);
    if (entity == nullptr) {
        return state;
    }

    const kaira::shared::Mat3 world = scene.worldMatrix(entityId);
    state.handle = handle;
    state.entityId = entityId;
    state.startTransform = entity->transform;
    state.startWorldPos = worldPos;
    state.startEntityWorldPos = {world[2][0], world[2][1]};
    state.startAxisX = normalizeOr({world[0][0], world[0][1]}, {1.0f, 0.0f});
    state.startAxisY = normalizeOr({world[1][0], world[1][1]}, {0.0f, 1.0f});

    if (entity->parent != kaira::shared::kInvalidEntityId) {
        const kaira::shared::Mat3 parentWorld = scene.worldMatrix(entity->parent);
        if (std::abs(glm::determinant(parentWorld)) >= 1e-6f) {
            state.invParentWorld = glm::inverse(parentWorld);
        }
    }
    return state;
}

MultiGizmoDragState beginMultiDrag(GizmoHandle handle,
                                   const kaira::shared::Scene &scene,
                                   const std::vector<kaira::shared::EntityId> &entityIds,
                                   const kaira::shared::Vec2 &worldPos)
{
    MultiGizmoDragState state{};
    state.handle = handle;
    state.startWorldPos = worldPos;

    const auto topLevel = SelectionUtils::filterTopLevelEntities(scene, entityIds);
    state.entries.reserve(topLevel.size());
    kaira::shared::Vec2 sum{0.0f, 0.0f};
    for (const auto id : topLevel) {
        const auto *entity = scene.findEntity(id);
        if (entity == nullptr) {
            continue;
        }
        const kaira::shared::Mat3 world = scene.worldMatrix(id);
        EntityDragEntry entry{};
        entry.entityId = id;
        entry.startTransform = entity->transform;
        entry.startEntityWorldPos = {world[2][0], world[2][1]};
        entry.startAxisX = normalizeOr({world[0][0], world[0][1]}, {1.0f, 0.0f});
        entry.startAxisY = normalizeOr({world[1][0], world[1][1]}, {0.0f, 1.0f});
        if (entity->parent != kaira::shared::kInvalidEntityId) {
            const kaira::shared::Mat3 parentWorld = scene.worldMatrix(entity->parent);
            if (std::abs(glm::determinant(parentWorld)) >= 1e-6f) {
                entry.invParentWorld = glm::inverse(parentWorld);
            }
        }
        sum += entry.startEntityWorldPos;
        state.entries.push_back(entry);
    }
    if (!state.entries.empty()) {
        const float invCount = 1.0f / static_cast<float>(state.entries.size());
        state.pivotWorldPos = {sum.x * invCount, sum.y * invCount};
    }
    return state;
}

kaira::shared::Transform2D applyDrag(const GizmoDragState &drag, const kaira::shared::Vec2 &currentWorldPos, bool snap, bool uniformScale)
{
    kaira::shared::Transform2D result = drag.startTransform;
    const kaira::shared::Vec2 worldDelta = currentWorldPos - drag.startWorldPos;

    switch (drag.handle) {
    case GizmoHandle::MoveX:
    case GizmoHandle::MoveY:
    case GizmoHandle::MoveXY: {
        kaira::shared::Vec2 newWorldPos = drag.startEntityWorldPos;
        if (drag.handle == GizmoHandle::MoveX || drag.handle == GizmoHandle::MoveXY) {
            newWorldPos.x += worldDelta.x;
        }
        if (drag.handle == GizmoHandle::MoveY || drag.handle == GizmoHandle::MoveXY) {
            newWorldPos.y += worldDelta.y;
        }
        result.position = transformPoint(drag.invParentWorld, newWorldPos);
        if (snap) {
            if (drag.handle == GizmoHandle::MoveX || drag.handle == GizmoHandle::MoveXY) {
                result.position.x = snapValue(result.position.x, kMoveSnapStep);
            }
            if (drag.handle == GizmoHandle::MoveY || drag.handle == GizmoHandle::MoveXY) {
                result.position.y = snapValue(result.position.y, kMoveSnapStep);
            }
        }
        break;
    }
    case GizmoHandle::RotateRing: {
        const kaira::shared::Vec2 startVec = drag.startWorldPos - drag.startEntityWorldPos;
        const kaira::shared::Vec2 curVec = currentWorldPos - drag.startEntityWorldPos;
        const float startAngle = std::atan2(startVec.y, startVec.x);
        const float curAngle = std::atan2(curVec.y, curVec.x);
        result.rotation = drag.startTransform.rotation + wrapAngle(curAngle - startAngle);
        if (snap) {
            result.rotation = snapValue(result.rotation, kRotateSnapStep);
        }
        break;
    }
    case GizmoHandle::ScaleX: {
        const kaira::shared::Vec2 startVec = drag.startWorldPos - drag.startEntityWorldPos;
        const kaira::shared::Vec2 curVec = currentWorldPos - drag.startEntityWorldPos;
        const float startProj = glm::dot(startVec, drag.startAxisX);
        if (std::abs(startProj) > 1e-3f) {
            const float ratio = glm::dot(curVec, drag.startAxisX) / startProj;
            result.scale.x = finalizeScale(drag.startTransform.scale.x * ratio, snap);
            if (uniformScale) {
                result.scale.y = finalizeScale(drag.startTransform.scale.y * ratio, snap);
            }
        }
        break;
    }
    case GizmoHandle::ScaleY: {
        const kaira::shared::Vec2 startVec = drag.startWorldPos - drag.startEntityWorldPos;
        const kaira::shared::Vec2 curVec = currentWorldPos - drag.startEntityWorldPos;
        const float startProj = glm::dot(startVec, drag.startAxisY);
        if (std::abs(startProj) > 1e-3f) {
            const float ratio = glm::dot(curVec, drag.startAxisY) / startProj;
            result.scale.y = finalizeScale(drag.startTransform.scale.y * ratio, snap);
            if (uniformScale) {
                result.scale.x = finalizeScale(drag.startTransform.scale.x * ratio, snap);
            }
        }
        break;
    }
    case GizmoHandle::ScaleUniform: {
        const float startDist = std::hypot(drag.startWorldPos.x - drag.startEntityWorldPos.x, drag.startWorldPos.y - drag.startEntityWorldPos.y);
        const float curDist = std::hypot(currentWorldPos.x - drag.startEntityWorldPos.x, currentWorldPos.y - drag.startEntityWorldPos.y);
        const float ratio = (startDist > 1e-3f) ? (curDist / startDist) : 1.0f;
        result.scale.x = finalizeScale(drag.startTransform.scale.x * ratio, snap);
        result.scale.y = finalizeScale(drag.startTransform.scale.y * ratio, snap);
        break;
    }
    case GizmoHandle::None:
        break;
    }

    return result;
}

std::vector<std::pair<kaira::shared::EntityId, kaira::shared::Transform2D>>
applyMultiDrag(const MultiGizmoDragState &drag, const kaira::shared::Vec2 &currentWorldPos, bool snap, bool uniformScale)
{
    std::vector<std::pair<kaira::shared::EntityId, kaira::shared::Transform2D>> results;
    if (drag.entries.empty()) {
        return results;
    }

    if (drag.entries.size() == 1) {
        const auto &e = drag.entries.front();
        GizmoDragState single{};
        single.handle = drag.handle;
        single.entityId = e.entityId;
        single.startTransform = e.startTransform;
        single.startWorldPos = drag.startWorldPos;
        single.startEntityWorldPos = e.startEntityWorldPos;
        single.startAxisX = e.startAxisX;
        single.startAxisY = e.startAxisY;
        single.invParentWorld = e.invParentWorld;
        results.emplace_back(e.entityId, applyDrag(single, currentWorldPos, snap, uniformScale));
        return results;
    }

    results.reserve(drag.entries.size());
    kaira::shared::Vec2 worldDelta = currentWorldPos - drag.startWorldPos;

    switch (drag.handle) {
    case GizmoHandle::MoveX:
    case GizmoHandle::MoveY:
    case GizmoHandle::MoveXY: {
        // snap the shared delta so relative spacing between selected entities stays intact
        if (drag.handle == GizmoHandle::MoveY) {
            worldDelta.x = 0.0f;
        }
        if (drag.handle == GizmoHandle::MoveX) {
            worldDelta.y = 0.0f;
        }
        if (snap) {
            if (drag.handle == GizmoHandle::MoveX || drag.handle == GizmoHandle::MoveXY) {
                worldDelta.x = snapValue(worldDelta.x, kMoveSnapStep);
            }
            if (drag.handle == GizmoHandle::MoveY || drag.handle == GizmoHandle::MoveXY) {
                worldDelta.y = snapValue(worldDelta.y, kMoveSnapStep);
            }
        }
        for (const auto &entry : drag.entries) {
            kaira::shared::Transform2D t = entry.startTransform;
            t.position = transformPoint(entry.invParentWorld, entry.startEntityWorldPos + worldDelta);
            results.emplace_back(entry.entityId, t);
        }
        break;
    }
    case GizmoHandle::RotateRing: {
        const kaira::shared::Vec2 startVec = drag.startWorldPos - drag.pivotWorldPos;
        const kaira::shared::Vec2 curVec = currentWorldPos - drag.pivotWorldPos;
        float deltaAngle = wrapAngle(std::atan2(curVec.y, curVec.x) - std::atan2(startVec.y, startVec.x));
        if (snap) {
            deltaAngle = snapValue(deltaAngle, kRotateSnapStep);
        }
        const float c = std::cos(deltaAngle);
        const float s = std::sin(deltaAngle);
        for (const auto &entry : drag.entries) {
            const kaira::shared::Vec2 offset = entry.startEntityWorldPos - drag.pivotWorldPos;
            const kaira::shared::Vec2 rotated{
                offset.x * c - offset.y * s,
                offset.x * s + offset.y * c,
            };
            const float parentDetSign = (glm::determinant(entry.invParentWorld) < 0.0f) ? -1.0f : 1.0f;
            kaira::shared::Transform2D t = entry.startTransform;
            t.position = transformPoint(entry.invParentWorld, drag.pivotWorldPos + rotated);
            t.rotation = entry.startTransform.rotation + deltaAngle * parentDetSign;
            results.emplace_back(entry.entityId, t);
        }
        break;
    }
    case GizmoHandle::ScaleX:
    case GizmoHandle::ScaleY:
    case GizmoHandle::ScaleUniform: {
        float ratioX = 1.0f;
        float ratioY = 1.0f;
        const kaira::shared::Vec2 startVec = drag.startWorldPos - drag.pivotWorldPos;
        const kaira::shared::Vec2 curVec = currentWorldPos - drag.pivotWorldPos;
        if (drag.handle == GizmoHandle::ScaleX) {
            if (std::abs(startVec.x) > 1e-3f) {
                ratioX = finalizeScaleRatio(curVec.x / startVec.x, snap);
                if (uniformScale) {
                    ratioY = ratioX;
                }
            }
        } else if (drag.handle == GizmoHandle::ScaleY) {
            if (std::abs(startVec.y) > 1e-3f) {
                ratioY = finalizeScaleRatio(curVec.y / startVec.y, snap);
                if (uniformScale) {
                    ratioX = ratioY;
                }
            }
        } else {
            const float startDist = std::hypot(startVec.x, startVec.y);
            const float curDist = std::hypot(curVec.x, curVec.y);
            const float ratio = (startDist > 1e-3f) ? finalizeScaleRatio(curDist / startDist, snap) : 1.0f;
            ratioX = ratio;
            ratioY = ratio;
        }
        for (const auto &entry : drag.entries) {
            const kaira::shared::Vec2 offset = entry.startEntityWorldPos - drag.pivotWorldPos;
            const kaira::shared::Vec2 newWorldPos{
                drag.pivotWorldPos.x + offset.x * ratioX,
                drag.pivotWorldPos.y + offset.y * ratioY,
            };
            const float localRatioX = projectWorldScaleRatio(entry.startAxisX, ratioX, ratioY);
            const float localRatioY = projectWorldScaleRatio(entry.startAxisY, ratioX, ratioY);
            kaira::shared::Transform2D t = entry.startTransform;
            t.position = transformPoint(entry.invParentWorld, newWorldPos);
            t.scale.x = finalizeScale(entry.startTransform.scale.x * localRatioX, false);
            t.scale.y = finalizeScale(entry.startTransform.scale.y * localRatioY, false);
            results.emplace_back(entry.entityId, t);
        }
        break;
    }
    case GizmoHandle::None:
        for (const auto &entry : drag.entries) {
            results.emplace_back(entry.entityId, entry.startTransform);
        }
        break;
    }

    return results;
}

void drawSelectionAndGizmo(kaira::runtime::Engine &engine,
                           ViewportTool tool,
                           const kaira::shared::Scene &scene,
                           kaira::shared::EntityId entityId,
                           GizmoHandle hoveredHandle,
                           GizmoHandle activeHandle)
{
    if (entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    drawSelectionAndGizmo(engine, tool, scene, std::vector<kaira::shared::EntityId>{entityId}, hoveredHandle, activeHandle);
}

void drawSelectionAndGizmo(kaira::runtime::Engine &engine,
                           ViewportTool tool,
                           const kaira::shared::Scene &scene,
                           const std::vector<kaira::shared::EntityId> &entityIds,
                           GizmoHandle hoveredHandle,
                           GizmoHandle activeHandle)
{
    const auto normalized = SelectionUtils::normalizeSelection(entityIds);
    if (normalized.empty()) {
        return;
    }

    const float unit = screenUnit(engine.camera());
    const auto primaryId = normalized.back();
    for (const auto id : normalized) {
        const auto &color = (normalized.size() > 1 && id == primaryId) ? kColorSelectionPrimary : kColorSelection;
        drawEntitySelectionOverlay(engine, scene, id, unit, color);
    }

    kaira::shared::Vec2 origin{0.0f, 0.0f};
    kaira::shared::Vec2 axisX{1.0f, 0.0f};
    kaira::shared::Vec2 axisY{0.0f, 1.0f};
    if (!computeGizmoFrame(scene, normalized, origin, axisX, axisY)) {
        return;
    }

    if (tool == ViewportTool::Move) {
        drawMoveGizmo(engine, origin, unit, hoveredHandle, activeHandle);
    } else if (tool == ViewportTool::Rotate) {
        drawRotateGizmo(engine, origin, unit, hoveredHandle, activeHandle);
    } else if (tool == ViewportTool::Scale) {
        drawScaleGizmo(engine, origin, axisX, axisY, unit, hoveredHandle, activeHandle);
    }
}

void drawMarqueeRect(kaira::runtime::Engine &engine, const kaira::shared::Vec2 &worldA, const kaira::shared::Vec2 &worldB)
{
    const float unit = screenUnit(engine.camera());
    const float minX = std::min(worldA.x, worldB.x);
    const float maxX = std::max(worldA.x, worldB.x);
    const float minY = std::min(worldA.y, worldB.y);
    const float maxY = std::max(worldA.y, worldB.y);
    const float thickness = 1.5f * unit;
    engine.addOverlayLine({minX, minY}, {maxX, minY}, thickness, kColorMarquee);
    engine.addOverlayLine({maxX, minY}, {maxX, maxY}, thickness, kColorMarquee);
    engine.addOverlayLine({maxX, maxY}, {minX, maxY}, thickness, kColorMarquee);
    engine.addOverlayLine({minX, maxY}, {minX, minY}, thickness, kColorMarquee);
}

kaira::shared::EntityId pickEntityAt(const kaira::shared::Scene &scene, const kaira::shared::Camera2D &camera, const kaira::shared::Vec2 &worldPos)
{
    const float fallbackRadius = 12.0f / std::max(camera.zoom, 0.0001f);

    for (auto it = scene.entities.rbegin(); it != scene.entities.rend(); ++it) {
        const kaira::shared::Mat3 worldMat = scene.worldMatrix(it->id);
        if (std::abs(glm::determinant(worldMat)) < 1e-6f) {
            continue;
        }
        const EntityPickShape shape = entityPickShape(*it);
        if (shape.kind == EntityPickShape::Kind::Point) {
            const kaira::shared::Vec2 origin{worldMat[2][0], worldMat[2][1]};
            if (std::hypot(worldPos.x - origin.x, worldPos.y - origin.y) <= fallbackRadius) {
                return it->id;
            }
            continue;
        }

        const glm::vec3 local = glm::inverse(worldMat) * glm::vec3(worldPos.x, worldPos.y, 1.0f);
        const float lx = local.x - shape.offset.x;
        const float ly = local.y - shape.offset.y;
        if (shape.kind == EntityPickShape::Kind::Box) {
            if (std::abs(lx) <= std::abs(shape.size.x) * 0.5f && std::abs(ly) <= std::abs(shape.size.y) * 0.5f) {
                return it->id;
            }
        } else if (std::hypot(lx, ly) <= shape.radius) {
            return it->id;
        }
    }
    return kaira::shared::kInvalidEntityId;
}

std::vector<kaira::shared::EntityId> pickEntitiesInRect(const kaira::shared::Scene &scene, const kaira::shared::Vec2 &worldA, const kaira::shared::Vec2 &worldB)
{
    const float rectMinX = std::min(worldA.x, worldB.x);
    const float rectMaxX = std::max(worldA.x, worldB.x);
    const float rectMinY = std::min(worldA.y, worldB.y);
    const float rectMaxY = std::max(worldA.y, worldB.y);

    std::vector<kaira::shared::EntityId> result;
    for (const auto &entity : scene.entities) {
        kaira::shared::Vec2 minPt{0.0f, 0.0f};
        kaira::shared::Vec2 maxPt{0.0f, 0.0f};
        computeEntityWorldAabb(scene, entity, minPt, maxPt);
        const bool overlaps = (maxPt.x >= rectMinX && minPt.x <= rectMaxX && maxPt.y >= rectMinY && minPt.y <= rectMaxY);
        if (overlaps) {
            result.push_back(entity.id);
        }
    }
    return result;
}

} // namespace ViewportTools
