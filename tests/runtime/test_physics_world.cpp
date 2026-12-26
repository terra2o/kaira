// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/runtime/physics_world.hpp>
#include <kaira/runtime/runtime_scene.hpp>

#include <algorithm>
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

bool approxEqual(float a, float b, float eps = 1e-2f)
{
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testInitGravityAndLifecycle()
{
    kaira::runtime::PhysicsWorld2D world;
    CHECK(!world.isInitialized());
    CHECK(world.init({0.0f, -9.81f}));
    CHECK(world.isInitialized());
    CHECK(approxEqual(world.gravity().y, -9.81f));

    world.setGravity({0.0f, -20.0f});
    CHECK(approxEqual(world.gravity().y, -20.0f));

    world.shutdown();
    CHECK(!world.isInitialized());
}

void testRaycastAndOverlap()
{
    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));

    kaira::shared::Transform t;
    t.position = {5.0f, 0.0f};

    kaira::shared::Collider2DComponent box;
    box.shape = kaira::shared::Collider2DShape::Box;
    box.size = {2.0f, 2.0f};

    const kaira::shared::EntityId entityId = 42;
    CHECK(world.createBodyForEntity(entityId, t, box, kaira::runtime::BodyType2D::Static));
    CHECK(world.hasBody(entityId));

    const auto hit = world.raycastClosest({0.0f, 0.0f}, {10.0f, 0.0f});
    CHECK(hit.hit);
    CHECK(hit.entity == entityId);
    CHECK(approxEqual(hit.point.x, 4.0f, 0.05f));

    const auto overlapping = world.overlapAabb({3.5f, -0.5f}, {4.5f, 0.5f});
    CHECK(std::find(overlapping.begin(), overlapping.end(), entityId) != overlapping.end());

    const auto miss = world.overlapAabb({-10.0f, -10.0f}, {-8.0f, -8.0f});
    CHECK(miss.empty());

    world.destroyBodyForEntity(entityId);
    CHECK(!world.hasBody(entityId));
}

void testDynamicVelocityAndStep()
{
    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, -10.0f}));

    kaira::shared::Transform t;
    t.position = {0.0f, 5.0f};

    kaira::shared::Collider2DComponent circle;
    circle.shape = kaira::shared::Collider2DShape::Circle;
    circle.radius = 0.5f;

    const kaira::shared::EntityId bodyId = 7;
    CHECK(world.createBodyForEntity(bodyId, t, circle, kaira::runtime::BodyType2D::Dynamic));

    world.step(0.1f, 4);
    const kaira::shared::Vec2 vel = world.linearVelocity(bodyId);
    CHECK(vel.y < -0.5f);

    world.clearBodies();
    CHECK(!world.hasBody(bodyId));
}

void testRigidBodySyncFromScene()
{
    kaira::shared::Scene scene;
    auto &rbOnly = scene.createEntity("BodyOnly");
    const kaira::shared::EntityId rbOnlyId = rbOnly.id;
    kaira::shared::RigidBody2DComponent rb;
    rb.bodyType = kaira::shared::RigidBody2DType::Dynamic;
    rb.gravityScale = 1.0f;
    rbOnly.setComponent(rb);

    auto &staticCol = scene.createEntity("StaticCollider");
    const kaira::shared::EntityId staticColId = staticCol.id;
    staticCol.transform.position = {10.0f, 0.0f};
    kaira::shared::Collider2DComponent col;
    col.shape = kaira::shared::Collider2DShape::Box;
    col.size = {2.0f, 2.0f};
    staticCol.setComponent(col);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(scene));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, -10.0f}));
    world.syncFromScene(runtimeScene);

    // body without collider should exist without error
    CHECK(world.hasBody(rbOnlyId));
    // collider without rigid body should act as static collider
    CHECK(world.hasBody(staticColId));
    const auto hit = world.raycastClosest({0.0f, 0.0f}, {20.0f, 0.0f});
    CHECK(hit.hit);
    CHECK(hit.entity == staticColId);
}

} // namespace

int main()
{
    testInitGravityAndLifecycle();
    testRaycastAndOverlap();
    testDynamicVelocityAndStep();
    testRigidBodySyncFromScene();
    return g_failures == 0 ? 0 : 1;
}
