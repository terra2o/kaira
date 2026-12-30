// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/lighting2d.hpp"
#include "kaira/runtime/runtime_scene.hpp"

#include <cmath>
#include <iostream>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

bool approxEqual(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

void testEffectiveAmbient()
{
    kaira::shared::Scene authored;
    authored.lightingEnabled = true;
    authored.ambientColor = {0.2f, 0.3f, 0.4f, 1.0f};
    authored.ambientIntensity = 0.5f;

    auto &dirOn = authored.createEntity("Sun");
    dirOn.setComponent(kaira::shared::DirectionalLight2DComponent{{1.0f, 0.5f, 0.25f, 1.0f}, 0.4f, true});

    auto &dirOff = authored.createEntity("DisabledSun");
    dirOff.setComponent(kaira::shared::DirectionalLight2DComponent{{1.0f, 1.0f, 1.0f, 1.0f}, 2.0f, false});

    kaira::runtime::RuntimeScene scene;
    scene.instantiate(authored);

    const kaira::shared::Vec4 total = kaira::runtime::computeEffectiveAmbient(scene);
    check(approxEqual(total.x, 0.5f), "ambient.x sums base and enabled directional light");
    check(approxEqual(total.y, 0.35f), "ambient.y sums base and enabled directional light");
    check(approxEqual(total.z, 0.3f), "ambient.z sums base and enabled directional light");
}

void testOccluderEdgeExtraction()
{
    std::vector<kaira::runtime::ShadowEdge2D> edges;

    kaira::runtime::LightOccluder2DComponent box;
    box.shape = kaira::shared::LightOccluder2DShape::Box;
    box.size = {2.0f, 4.0f};
    box.enabled = true;
    kaira::runtime::extractOccluderEdges(box, kaira::shared::Mat3(1.0f), edges);
    check(edges.size() == 4, "box occluder yields 4 edges");

    edges.clear();
    kaira::runtime::LightOccluder2DComponent circle;
    circle.shape = kaira::shared::LightOccluder2DShape::Circle;
    circle.radius = 1.0f;
    circle.enabled = true;
    kaira::runtime::extractOccluderEdges(circle, kaira::shared::Mat3(1.0f), edges);
    check(edges.size() == 16, "circle occluder yields 16 edges");

    edges.clear();
    kaira::runtime::LightOccluder2DComponent openPoly;
    openPoly.shape = kaira::shared::LightOccluder2DShape::Polygon;
    openPoly.closed = false;
    openPoly.polygon = {{-1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}};
    kaira::runtime::extractOccluderEdges(openPoly, kaira::shared::Mat3(1.0f), edges);
    check(edges.size() == 2, "open polygon with 3 vertices yields 2 edges");
    check(edges[0].doubleSided && edges[1].doubleSided, "open polygon edges are double-sided");

    // clockwise closed polygon should normalize to CCW so outward normals match CCW box
    std::vector<kaira::runtime::ShadowEdge2D> cwEdges;
    kaira::runtime::LightOccluder2DComponent cwBox;
    cwBox.shape = kaira::shared::LightOccluder2DShape::Polygon;
    cwBox.closed = true;
    cwBox.polygon = {{-1.0f, -1.0f}, {-1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}};
    kaira::runtime::extractOccluderEdges(cwBox, kaira::shared::Mat3(1.0f), cwEdges);
    check(cwEdges.size() == 4, "closed clockwise polygon yields 4 edges");

    std::vector<kaira::shared::Vec2> cwShadowVerts;
    kaira::runtime::buildShadowVolumeTriangles({0.0f, 5.0f}, 10.0f, cwEdges, cwShadowVerts);
    check(!cwShadowVerts.empty(), "clockwise closed polygon still casts shadows");
}

void testShadowVolumeAndAabb()
{
    kaira::runtime::LightOccluder2DComponent box;
    box.shape = kaira::shared::LightOccluder2DShape::Box;
    box.size = {2.0f, 2.0f};
    std::vector<kaira::runtime::ShadowEdge2D> edges;
    kaira::runtime::extractOccluderEdges(box, kaira::shared::Mat3(1.0f), edges);

    const auto lightAabb = kaira::runtime::computeLightAabb({0.0f, 5.0f}, 10.0f);
    const auto occAabb = kaira::runtime::computeEdgesAabb(edges);
    check(kaira::runtime::aabbOverlaps(lightAabb, occAabb), "overlapping light and occluder AABBs detected");

    const auto farLightAabb = kaira::runtime::computeLightAabb({50.0f, 50.0f}, 2.0f);
    check(!kaira::runtime::aabbOverlaps(farLightAabb, occAabb), "distant light AABB culled");

    std::vector<kaira::shared::Vec2> verts;
    kaira::runtime::buildShadowVolumeTriangles({0.0f, 5.0f}, 10.0f, edges, verts);
    // from (0, 5), the bottom edge (y=-1) faces away and casts 2 triangles (6 vertices)
    check(verts.size() == 6 || verts.size() == 18, "shadow volume emits multiple of 6 vertices");
    check(verts.size() % 6 == 0, "shadow volume emits full quads as 2 triangles");
}

void testAttenuation()
{
    check(approxEqual(kaira::runtime::evaluatePointLightAttenuation(0.0f, 5.0f, 1.0f), 1.0f), "attenuation is 1 at center");
    check(approxEqual(kaira::runtime::evaluatePointLightAttenuation(5.0f, 5.0f, 1.0f), 0.0f), "attenuation is 0 at radius");
    check(approxEqual(kaira::runtime::evaluatePointLightAttenuation(7.0f, 5.0f, 1.0f), 0.0f), "attenuation is 0 beyond radius");
    const float midLinear = kaira::runtime::evaluatePointLightAttenuation(2.5f, 5.0f, 1.0f);
    const float midSharp = kaira::runtime::evaluatePointLightAttenuation(2.5f, 5.0f, 2.0f);
    check(approxEqual(midLinear, 0.5f), "linear attenuation is 0.5 at half radius");
    check(approxEqual(midSharp, 0.25f), "quadratic falloff is 0.25 at half radius");
}

} // namespace

int main()
{
    testEffectiveAmbient();
    testOccluderEdgeExtraction();
    testShadowVolumeAndAabb();
    testAttenuation();
    return g_failures == 0 ? 0 : 1;
}
