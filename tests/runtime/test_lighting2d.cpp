// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/lighting2d.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/tilemap_loader.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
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

void testTilemapOccluderEdgeGroups()
{
    kaira::shared::TilemapData map;
    map.width = 10;
    map.height = 10;
    map.tileWidth = 16;
    map.tileHeight = 16;

    kaira::shared::ObjectLayer hiddenLayer;
    hiddenLayer.name = "occluders";
    hiddenLayer.visible = false;
    hiddenLayer.isOccluder = true;
    kaira::shared::MapObject hiddenRect;
    hiddenRect.position = {0.0f, 0.0f};
    hiddenRect.size = {32.0f, 32.0f};
    hiddenLayer.objects.push_back(hiddenRect);
    map.objectLayers.push_back(hiddenLayer);

    kaira::shared::ObjectLayer occLayer;
    occLayer.name = "occluders";
    occLayer.visible = true;
    occLayer.isOccluder = true;

    // point object must be skipped
    kaira::shared::MapObject point;
    point.isPoint = true;
    point.position = {8.0f, 8.0f};
    occLayer.objects.push_back(point);

    // rectangle (32x16 at 16,16 with ppu=16 -> 2x1 in world units)
    kaira::shared::MapObject rect;
    rect.position = {16.0f, 16.0f};
    rect.size = {32.0f, 16.0f};
    occLayer.objects.push_back(rect);

    // ellipse
    kaira::shared::MapObject ellipse;
    ellipse.isEllipse = true;
    ellipse.position = {64.0f, 0.0f};
    ellipse.size = {32.0f, 16.0f};
    occLayer.objects.push_back(ellipse);

    // closed polygon
    kaira::shared::MapObject poly;
    poly.position = {0.0f, 64.0f};
    poly.polygon = {{0.0f, 0.0f}, {32.0f, 0.0f}, {16.0f, 32.0f}};
    occLayer.objects.push_back(poly);

    // open polyline
    kaira::shared::MapObject line;
    line.isPolyline = true;
    line.position = {0.0f, 96.0f};
    line.polygon = {{0.0f, 0.0f}, {16.0f, 0.0f}, {32.0f, 16.0f}};
    occLayer.objects.push_back(line);

    map.objectLayers.push_back(occLayer);

    std::vector<std::vector<kaira::runtime::ShadowEdge2D>> groups;
    kaira::runtime::extractTilemapOccluderEdgeGroups(map, 0.0f, kaira::shared::Mat3(1.0f), groups);
    check(groups.size() == 4, "tilemap extracts 4 non-point occluder groups from visible layer");
    if (groups.size() == 4) {
        check(groups[0].size() == 4, "tilemap rect produces 4 edges");
        const auto rectAabb = kaira::runtime::computeEdgesAabb(groups[0]);
        check(approxEqual(rectAabb.min.x, 1.0f) && approxEqual(rectAabb.max.x, 3.0f), "tilemap rect x scaled by ppu=16");
        check(approxEqual(rectAabb.min.y, -2.0f) && approxEqual(rectAabb.max.y, -1.0f), "tilemap rect y negated into y-up world space");
        check(groups[1].size() == 16, "tilemap ellipse produces 16 edges");
        check(groups[2].size() == 3, "tilemap closed polygon produces 3 edges");
        check(!groups[2][0].doubleSided, "tilemap closed polygon edges are single-sided");
        check(groups[3].size() == 2, "tilemap open polyline produces 2 edges");
        check(groups[3][0].doubleSided && groups[3][1].doubleSided, "tilemap open polyline edges are double-sided");
    }
}

void testTmxOccluderLayerDetection()
{
    const std::filesystem::path tmpPath = std::filesystem::temp_directory_path() / "kaira_test_occluders.tmx";
    {
        std::ofstream out(tmpPath, std::ios::out | std::ios::trunc);
        out << R"xml(<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" orientation="orthogonal" renderorder="right-down" width="4" height="4" tilewidth="16" tileheight="16">
 <objectgroup id="1" name="Occluders">
  <object id="1" x="0" y="0" width="32" height="16"/>
 </objectgroup>
 <objectgroup id="2" name="occluders">
  <properties>
   <property name="occluder" type="bool" value="false"/>
  </properties>
  <object id="2" x="0" y="0" width="16" height="16"/>
 </objectgroup>
 <objectgroup id="3" name="CustomWalls">
  <properties>
   <property name="collision" type="bool" value="true"/>
   <property name="occluder" type="bool" value="true"/>
  </properties>
  <object id="3" x="16" y="16" width="16" height="16"/>
 </objectgroup>
</map>
)xml";
    }

    kaira::shared::TilemapData loaded;
    std::string error;
    const bool ok = kaira::runtime::loadTmxMap(tmpPath, tmpPath.parent_path(), loaded, &error);
    std::error_code ec;
    std::filesystem::remove(tmpPath, ec);

    check(ok, "load temp TMX with occluder layers");
    check(loaded.objectLayers.size() == 3, "TMX loaded 3 object layers");
    if (loaded.objectLayers.size() == 3) {
        check(loaded.objectLayers[0].isOccluder && !loaded.objectLayers[0].isCollision, "layer named 'Occluders' sets isOccluder");
        check(!loaded.objectLayers[1].isOccluder, "occluder=false property overrides layer name");
        check(loaded.objectLayers[2].isOccluder && loaded.objectLayers[2].isCollision, "custom layer supports both collision and occluder flags");
    }
}

} // namespace

int main()
{
    testEffectiveAmbient();
    testOccluderEdgeExtraction();
    testShadowVolumeAndAabb();
    testAttenuation();
    testTilemapOccluderEdgeGroups();
    testTmxOccluderLayerDetection();
    return g_failures == 0 ? 0 : 1;
}
