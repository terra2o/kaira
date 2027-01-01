// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/shared/camera2d.hpp>
#include <kaira/shared/scene.hpp>

#include <cmath>
#include <iostream>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

bool approxEqual(float a, float b, float eps = 1e-3f)
{
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testTransformToMatrix()
{
    kaira::shared::Transform2D t;
    t.position = {10.0f, 20.0f};
    t.rotation = 0.0f;
    t.scale = {2.0f, 3.0f};

    const kaira::shared::Mat3 m = t.toMatrix();
    const glm::vec3 p = m * glm::vec3(4.0f, 5.0f, 1.0f);
    CHECK(approxEqual(p.x, 18.0f));
    CHECK(approxEqual(p.y, 35.0f));
}

void testTransformRotation()
{
    kaira::shared::Transform2D t;
    t.rotation = glm::radians(90.0f);

    const kaira::shared::Mat3 m = t.toMatrix();
    const glm::vec3 p = m * glm::vec3(1.0f, 0.0f, 1.0f);
    CHECK(approxEqual(p.x, 0.0f));
    CHECK(approxEqual(p.y, 1.0f));
}

void testSceneWorldMatrix()
{
    kaira::shared::Scene scene;
    auto &parent = scene.createEntity("Parent");
    parent.transform.position = {5.0f, 10.0f};
    parent.transform.scale = {2.0f, 2.0f};

    auto &child = scene.createEntity("Child", parent.id);
    child.transform.position = {3.0f, -1.0f};

    const kaira::shared::Mat3 world = scene.worldMatrix(child.id);
    const glm::vec3 origin = world * glm::vec3(0.0f, 0.0f, 1.0f);
    CHECK(approxEqual(origin.x, 11.0f));
    CHECK(approxEqual(origin.y, 8.0f));

    // unknown entity id returns identity
    const kaira::shared::Mat3 id = scene.worldMatrix(9999);
    CHECK(approxEqual(id[0][0], 1.0f));
    CHECK(approxEqual(id[1][1], 1.0f));
    CHECK(approxEqual(id[2][0], 0.0f));
    CHECK(approxEqual(id[2][1], 0.0f));
}

void testCamera2DRoundTrip()
{
    kaira::shared::Camera2D cam;
    cam.setViewportSize(800.0f, 600.0f);
    cam.position = {50.0f, -25.0f};
    cam.zoom = 2.0f;

    const kaira::shared::Vec2 centerScreen = cam.worldToScreen(cam.position);
    CHECK(approxEqual(centerScreen.x, 400.0f));
    CHECK(approxEqual(centerScreen.y, 300.0f));

    const kaira::shared::Vec2 worldSample{120.0f, 15.0f};
    const kaira::shared::Vec2 screenSample = cam.worldToScreen(worldSample);
    const kaira::shared::Vec2 backToWorld = cam.screenToWorld(screenSample);
    CHECK(approxEqual(backToWorld.x, worldSample.x));
    CHECK(approxEqual(backToWorld.y, worldSample.y));
}

} // namespace

int main()
{
    testTransformToMatrix();
    testTransformRotation();
    testSceneWorldMatrix();
    testCamera2DRoundTrip();
    return g_failures == 0 ? 0 : 1;
}
