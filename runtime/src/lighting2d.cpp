// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/lighting2d.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kaira::runtime
{

namespace
{

constexpr int kCircleOccluderSegments = 16;
constexpr float kEdgeEpsilon = 1e-6f;

shared::Vec2 transformPoint(const shared::Mat3 &world, shared::Vec2 local)
{
    return {
        world[0][0] * local.x + world[1][0] * local.y + world[2][0],
        world[0][1] * local.x + world[1][1] * local.y + world[2][1],
    };
}

float signedPolygonArea(std::span<const shared::Vec2> vertices)
{
    float area2 = 0.0f;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const shared::Vec2 &a = vertices[i];
        const shared::Vec2 &b = vertices[(i + 1) % vertices.size()];
        area2 += a.x * b.y - b.x * a.y;
    }
    return area2 * 0.5f;
}

void appendLoopEdges(std::span<const shared::Vec2> worldVerts, bool closed, std::vector<ShadowEdge2D> &outEdges)
{
    if (worldVerts.size() < 2) {
        return;
    }
    const std::size_t edgeCount = closed ? worldVerts.size() : (worldVerts.size() - 1);
    for (std::size_t i = 0; i < edgeCount; ++i) {
        const shared::Vec2 a = worldVerts[i];
        const shared::Vec2 b = worldVerts[(i + 1) % worldVerts.size()];
        const shared::Vec2 d = b - a;
        if (d.x * d.x + d.y * d.y <= kEdgeEpsilon * kEdgeEpsilon) {
            continue;
        }
        outEdges.push_back(ShadowEdge2D{a, b, !closed});
    }
}

} // namespace

shared::Vec4 computeEffectiveAmbient(const RuntimeScene &scene)
{
    const shared::Vec4 &ambient = scene.ambientColor();
    const float intensity = std::max(0.0f, scene.ambientIntensity());
    shared::Vec4 total{ambient.x * intensity, ambient.y * intensity, ambient.z * intensity, 1.0f};

    const auto &registry = scene.registry();
    const auto view = registry.view<DirectionalLight2DComponent>();
    for (const entt::entity entity : view) {
        const auto &dir = view.get<DirectionalLight2DComponent>(entity);
        if (!dir.enabled || !scene.isEntityEnabledInHierarchy(entity) || dir.intensity <= 0.0f) {
            continue;
        }
        total.x += dir.color.x * dir.intensity;
        total.y += dir.color.y * dir.intensity;
        total.z += dir.color.z * dir.intensity;
    }

    total.x = std::max(0.0f, total.x);
    total.y = std::max(0.0f, total.y);
    total.z = std::max(0.0f, total.z);
    return total;
}

WorldAabb2D computeLightAabb(shared::Vec2 center, float radius)
{
    const float r = std::max(0.0f, radius);
    return {
        {center.x - r, center.y - r},
        {center.x + r, center.y + r},
    };
}

WorldAabb2D computeEdgesAabb(std::span<const ShadowEdge2D> edges)
{
    if (edges.empty()) {
        return {};
    }
    shared::Vec2 minPt = edges.front().a;
    shared::Vec2 maxPt = edges.front().a;
    for (const auto &edge : edges) {
        minPt.x = std::min({minPt.x, edge.a.x, edge.b.x});
        minPt.y = std::min({minPt.y, edge.a.y, edge.b.y});
        maxPt.x = std::max({maxPt.x, edge.a.x, edge.b.x});
        maxPt.y = std::max({maxPt.y, edge.a.y, edge.b.y});
    }
    return {minPt, maxPt};
}

bool aabbOverlaps(const WorldAabb2D &a, const WorldAabb2D &b)
{
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y && a.max.y >= b.min.y;
}

void extractOccluderEdges(const LightOccluder2DComponent &occluder, const shared::Mat3 &world, std::vector<ShadowEdge2D> &outEdges)
{
    if (!occluder.enabled) {
        return;
    }

    std::vector<shared::Vec2> worldVerts;
    if (occluder.shape == shared::LightOccluder2DShape::Box) {
        const shared::Vec2 half = occluder.size * 0.5f;
        const shared::Vec2 local[4] = {
            occluder.offset + shared::Vec2{-half.x, -half.y},
            occluder.offset + shared::Vec2{half.x, -half.y},
            occluder.offset + shared::Vec2{half.x, half.y},
            occluder.offset + shared::Vec2{-half.x, half.y},
        };
        worldVerts.reserve(4);
        for (const auto &p : local) {
            worldVerts.push_back(transformPoint(world, p));
        }
        if (signedPolygonArea(worldVerts) < 0.0f) {
            std::reverse(worldVerts.begin(), worldVerts.end());
        }
        appendLoopEdges(worldVerts, true, outEdges);
        return;
    }

    if (occluder.shape == shared::LightOccluder2DShape::Circle) {
        if (occluder.radius <= 0.0f) {
            return;
        }
        worldVerts.reserve(kCircleOccluderSegments);
        const float step = (2.0f * std::numbers::pi_v<float>) / static_cast<float>(kCircleOccluderSegments);
        for (int i = 0; i < kCircleOccluderSegments; ++i) {
            const float angle = step * static_cast<float>(i);
            const shared::Vec2 local = occluder.offset + shared::Vec2{std::cos(angle) * occluder.radius, std::sin(angle) * occluder.radius};
            worldVerts.push_back(transformPoint(world, local));
        }
        if (signedPolygonArea(worldVerts) < 0.0f) {
            std::reverse(worldVerts.begin(), worldVerts.end());
        }
        appendLoopEdges(worldVerts, true, outEdges);
        return;
    }

    if (occluder.polygon.size() < 2) {
        return;
    }
    worldVerts.reserve(occluder.polygon.size());
    for (const auto &p : occluder.polygon) {
        worldVerts.push_back(transformPoint(world, occluder.offset + p));
    }
    // normalize closed polygon winding to CCW so outward edge normals stay consistent
    if (occluder.closed && worldVerts.size() >= 3 && signedPolygonArea(worldVerts) < 0.0f) {
        std::reverse(worldVerts.begin(), worldVerts.end());
    }
    appendLoopEdges(worldVerts, occluder.closed, outEdges);
}

void extractTilemapOccluderEdgeGroups(const shared::TilemapData &tilemap,
                                      float pixelsPerUnit,
                                      const shared::Mat3 &world,
                                      std::vector<std::vector<ShadowEdge2D>> &outGroups)
{
    const float ppu = tilemap.resolvePixelsPerUnit(pixelsPerUnit);
    if (ppu <= 0.0f) {
        return;
    }
    const float invPpu = 1.0f / ppu;

    for (const auto &objLayer : tilemap.objectLayers) {
        if (!objLayer.isOccluder || !objLayer.visible) {
            continue;
        }
        for (const auto &obj : objLayer.objects) {
            if (obj.isPoint) {
                continue;
            }

            const float cosR = std::cos(obj.rotation);
            const float sinR = std::sin(obj.rotation);
            auto toWorld = [&](shared::Vec2 localPx) -> shared::Vec2 {
                // Tiled rotates clockwise in y-down pixel space before negating y into world space
                const float rx = localPx.x * cosR - localPx.y * sinR;
                const float ry = localPx.x * sinR + localPx.y * cosR;
                const shared::Vec2 localWorld{(obj.position.x + rx) * invPpu, -(obj.position.y + ry) * invPpu};
                return transformPoint(world, localWorld);
            };

            std::vector<shared::Vec2> worldVerts;
            bool closed = true;
            if (!obj.polygon.empty()) {
                if (obj.polygon.size() < 2) {
                    continue;
                }
                closed = !obj.isPolyline;
                worldVerts.reserve(obj.polygon.size());
                for (const auto &pt : obj.polygon) {
                    worldVerts.push_back(toWorld(pt));
                }
            } else if (obj.isEllipse) {
                const float rx = obj.size.x * 0.5f;
                const float ry = obj.size.y * 0.5f;
                if (rx <= kEdgeEpsilon || ry <= kEdgeEpsilon) {
                    continue;
                }
                worldVerts.reserve(kCircleOccluderSegments);
                const float step = (2.0f * std::numbers::pi_v<float>) / static_cast<float>(kCircleOccluderSegments);
                for (int i = 0; i < kCircleOccluderSegments; ++i) {
                    const float angle = step * static_cast<float>(i);
                    worldVerts.push_back(toWorld({rx + std::cos(angle) * rx, ry + std::sin(angle) * ry}));
                }
            } else {
                const float w = obj.size.x;
                const float h = obj.size.y;
                if (w <= kEdgeEpsilon || h <= kEdgeEpsilon) {
                    continue;
                }
                worldVerts.reserve(4);
                worldVerts.push_back(toWorld({0.0f, 0.0f}));
                worldVerts.push_back(toWorld({w, 0.0f}));
                worldVerts.push_back(toWorld({w, h}));
                worldVerts.push_back(toWorld({0.0f, h}));
            }

            if (closed && worldVerts.size() >= 3 && signedPolygonArea(worldVerts) < 0.0f) {
                std::reverse(worldVerts.begin(), worldVerts.end());
            }

            std::vector<ShadowEdge2D> edges;
            appendLoopEdges(worldVerts, closed, edges);
            if (!edges.empty()) {
                outGroups.push_back(std::move(edges));
            }
        }
    }
}

void buildShadowVolumeTriangles(shared::Vec2 lightPos, float lightRadius, std::span<const ShadowEdge2D> edges, std::vector<shared::Vec2> &outVertices)
{
    if (lightRadius <= 0.0f) {
        return;
    }

    const float extrudeDistance = lightRadius * 2.5f;
    for (const auto &edge : edges) {
        const shared::Vec2 edgeVec = edge.b - edge.a;
        const float edgeLenSq = edgeVec.x * edgeVec.x + edgeVec.y * edgeVec.y;
        if (edgeLenSq <= kEdgeEpsilon * kEdgeEpsilon) {
            continue;
        }

        if (!edge.doubleSided) {
            // for CCW closed polygons, (edgeVec.y, -edgeVec.x) points outward
            const shared::Vec2 outwardNormal{edgeVec.y, -edgeVec.x};
            const shared::Vec2 mid = (edge.a + edge.b) * 0.5f;
            const shared::Vec2 toLight = lightPos - mid;
            // extrude edges facing away from the light so the front face stays lit
            if (outwardNormal.x * toLight.x + outwardNormal.y * toLight.y > 0.0f) {
                continue;
            }
        }

        const shared::Vec2 dirA = edge.a - lightPos;
        const shared::Vec2 dirB = edge.b - lightPos;
        const float lenA = std::hypot(dirA.x, dirA.y);
        const float lenB = std::hypot(dirB.x, dirB.y);
        if (lenA <= kEdgeEpsilon || lenB <= kEdgeEpsilon) {
            continue;
        }

        const shared::Vec2 farA = edge.a + (dirA / lenA) * extrudeDistance;
        const shared::Vec2 farB = edge.b + (dirB / lenB) * extrudeDistance;

        outVertices.push_back(edge.a);
        outVertices.push_back(edge.b);
        outVertices.push_back(farB);

        outVertices.push_back(edge.a);
        outVertices.push_back(farB);
        outVertices.push_back(farA);
    }
}

float evaluatePointLightAttenuation(float distance, float radius, float falloff)
{
    if (radius <= 0.0f || distance >= radius) {
        return 0.0f;
    }
    const float normalized = std::clamp(distance / radius, 0.0f, 1.0f);
    return std::pow(1.0f - normalized, std::max(falloff, 0.01f));
}

} // namespace kaira::runtime
