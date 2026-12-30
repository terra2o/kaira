// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/shared/math.hpp"
#include "kaira/shared/tilemap.hpp"

#include <span>
#include <vector>

namespace kaira::runtime
{

/// world-space line segment belonging to a 2D shadow occluder
struct ShadowEdge2D {
    shared::Vec2 a{0.0f, 0.0f}; ///< segment start point
    shared::Vec2 b{0.0f, 0.0f}; ///< segment end point
    bool doubleSided = false; ///< true for open polylines that should cast shadows from either side
};

/// axis-aligned 2D world bounding box
struct WorldAabb2D {
    shared::Vec2 min{0.0f, 0.0f}; ///< minimum corner
    shared::Vec2 max{0.0f, 0.0f}; ///< maximum corner
};

/// computes the uniform base light color (RGB, alpha 1.0) combining scene ambient and enabled directional lights
[[nodiscard]] shared::Vec4 computeEffectiveAmbient(const RuntimeScene &scene);

/// returns the world-space axis-aligned bounds of a point light
[[nodiscard]] WorldAabb2D computeLightAabb(shared::Vec2 center, float radius);

/// returns the axis-aligned bounds enclosing `edges`
[[nodiscard]] WorldAabb2D computeEdgesAabb(std::span<const ShadowEdge2D> edges);

/// returns true when two 2D axis-aligned bounding boxes overlap or touch
[[nodiscard]] bool aabbOverlaps(const WorldAabb2D &a, const WorldAabb2D &b);

/// converts a `LightOccluder2DComponent` and its world matrix into world-space shadow edges
void extractOccluderEdges(const LightOccluder2DComponent &occluder, const shared::Mat3 &world, std::vector<ShadowEdge2D> &outEdges);

/// extracts one edge list per non-point object on visible occluder layers of a `TilemapData`
void extractTilemapOccluderEdgeGroups(const shared::TilemapData &tilemap,
                                      float pixelsPerUnit,
                                      const shared::Mat3 &world,
                                      std::vector<std::vector<ShadowEdge2D>> &outGroups);

/// appends extruded shadow volume triangle vertices (6 `Vec2` per casting edge) away from `lightPos`
void buildShadowVolumeTriangles(shared::Vec2 lightPos, float lightRadius, std::span<const ShadowEdge2D> edges, std::vector<shared::Vec2> &outVertices);

/// evaluates radial point light falloff matching `light2d.frag` (1 at center, 0 at/beyond `radius`)
[[nodiscard]] float evaluatePointLightAttenuation(float distance, float radius, float falloff);

} // namespace kaira::runtime
