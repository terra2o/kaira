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

    kaira::shared::Transform2D t;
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

    kaira::shared::Transform2D t;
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
    // collider without rigid body must not create a physics body
    CHECK(!world.hasBody(staticColId));
    const auto hit = world.raycastClosest({0.0f, 0.0f}, {20.0f, 0.0f});
    CHECK(!hit.hit);
}

void testParentedRigidBodyUsesWorldTransform()
{
    kaira::shared::Scene scene;
    auto &root = scene.createEntity("PlayerInstance");
    root.transform.position = {5.0f, -10.0f};
    const kaira::shared::EntityId rootId = root.id;

    auto &body = scene.createEntity("RigidBody2D", rootId);
    body.transform.position = {0.0f, 0.0f};
    kaira::shared::RigidBody2DComponent rb;
    body.setComponent(rb);
    const kaira::shared::EntityId bodyId = body.id;

    auto &col = scene.createEntity("Collider2D", bodyId);
    kaira::shared::Collider2DComponent collider;
    collider.shape = kaira::shared::Collider2DShape::Box;
    collider.size = {1.0f, 1.0f};
    col.setComponent(collider);
    const kaira::shared::EntityId colId = col.id;

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(scene));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));
    world.syncFromScene(runtimeScene);

    // raycast at the parented world position must hit the body's collider
    const auto hitWorld = world.raycastClosest({2.0f, -10.0f}, {6.0f, 0.0f});
    CHECK(hitWorld.hit);
    CHECK(hitWorld.entity == colId);

    // raycast at the unparented local origin (0, 0) must miss
    const auto missLocal = world.raycastClosest({-2.0f, 0.0f}, {4.0f, 0.0f});
    CHECK(!missLocal.hit);

    // syncToScene without motion must preserve local position (0, 0)
    world.step(1.0f / 60.0f, 4);
    world.syncToScene(runtimeScene);
    const entt::entity bodyHandle = runtimeScene.findEntity(bodyId);
    const auto &tr = runtimeScene.registry().get<kaira::runtime::TransformComponent>(bodyHandle);
    CHECK(approxEqual(tr.local.position.x, 0.0f));
    CHECK(approxEqual(tr.local.position.y, 0.0f));
}

void testIsGrounded()
{
    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));

    kaira::shared::Collider2DComponent box;
    box.shape = kaira::shared::Collider2DShape::Box;
    box.size = {1.0f, 1.0f};

    kaira::shared::Collider2DComponent groundBox;
    groundBox.shape = kaira::shared::Collider2DShape::Box;
    groundBox.size = {4.0f, 1.0f};

    // flat ground top is at y = 0.0
    kaira::shared::Transform2D groundTr;
    groundTr.position = {0.0f, -0.5f};
    CHECK(world.createBodyForEntity(1, groundTr, groundBox, kaira::runtime::BodyType2D::Static));

    // player standing flush on flat ground (bottom at y = 0.0)
    kaira::shared::Transform2D playerTr;
    playerTr.position = {0.0f, 0.5f};
    CHECK(world.createBodyForEntity(2, playerTr, box, kaira::runtime::BodyType2D::Dynamic));
    CHECK(world.isGrounded(2));

    // player hanging over the right edge (only left foot ray hits ground at x <= 2.0)
    playerTr.position = {2.35f, 0.5f};
    CHECK(world.createBodyForEntity(2, playerTr, box, kaira::runtime::BodyType2D::Dynamic));
    CHECK(world.isGrounded(2));

    // player clearly airborne
    playerTr.position = {0.0f, 2.0f};
    CHECK(world.createBodyForEntity(2, playerTr, box, kaira::runtime::BodyType2D::Dynamic));
    CHECK(!world.isGrounded(2));

    // sensor beneath airborne player must not count as ground
    kaira::shared::Collider2DComponent triggerBox;
    triggerBox.shape = kaira::shared::Collider2DShape::Box;
    triggerBox.size = {4.0f, 1.0f};
    triggerBox.isTrigger = true;
    kaira::shared::Transform2D triggerTr;
    triggerTr.position = {0.0f, 1.0f};
    CHECK(world.createBodyForEntity(3, triggerTr, triggerBox, kaira::runtime::BodyType2D::Static));
    CHECK(!world.isGrounded(2));

    // missing entity body returns false
    CHECK(!world.isGrounded(999));

    // player hovering slightly above a platform is grounded only when extraDistance covers the gap
    playerTr.position = {0.0f, 0.7f};
    CHECK(world.createBodyForEntity(2, playerTr, box, kaira::runtime::BodyType2D::Dynamic));
    CHECK(!world.isGrounded(2, 0.1f));
    CHECK(world.isGrounded(2, 0.3f));

    // steep surface exceeding maxSlopeDegrees is rejected
    kaira::shared::Transform2D slopeTr;
    slopeTr.position = {10.0f, -0.5f};
    slopeTr.rotation = 1.2f; // ~68.8 degrees
    CHECK(world.createBodyForEntity(4, slopeTr, groundBox, kaira::runtime::BodyType2D::Static));
    // position above the long steep face (at x=9.45 the face is around y=-0.53)
    playerTr.position = {9.0f, 0.5f};
    CHECK(world.createBodyForEntity(2, playerTr, box, kaira::runtime::BodyType2D::Dynamic));
    CHECK(!world.isGrounded(2, 0.8f, 60.0f));
    CHECK(world.isGrounded(2, 0.8f, 75.0f));
}

void testTilemapLandingSlideAcrossSeams()
{
    kaira::shared::TilemapData tilemap;
    tilemap.width = 10;
    tilemap.height = 1;
    tilemap.tileWidth = 16;
    tilemap.tileHeight = 16;

    kaira::shared::TilesetInfo tileset;
    tileset.tileWidth = 16;
    tileset.tileHeight = 16;
    kaira::shared::TileCollisionShape fullTile;
    fullTile.position = {0.0f, 0.0f};
    fullTile.size = {16.0f, 16.0f};
    tileset.collisions.emplace_back(0, std::vector<kaira::shared::TileCollisionShape>{fullTile});
    tilemap.tilesets.push_back(std::move(tileset));

    kaira::shared::TileLayer layer;
    layer.width = 10;
    layer.height = 1;
    layer.cells.assign(10, kaira::shared::TileCell{.localId = 0, .tilesetIndex = 0, .flipFlags = 0});
    tilemap.tileLayers.push_back(std::move(layer));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, -20.0f}));

    kaira::shared::Transform2D mapTr;
    CHECK(world.createTilemapBody(100, mapTr, tilemap, 16.0f));

    kaira::shared::RigidBody2DComponent rb;
    rb.friction = 0.3f;
    rb.fixedRotation = true;
    kaira::shared::Collider2DComponent box;
    box.shape = kaira::shared::Collider2DShape::Box;
    box.size = {0.8f, 0.8f};

    kaira::shared::Transform2D playerTr;
    playerTr.position = {1.0f, 1.5f};
    const kaira::shared::EntityId playerId = 101;
    CHECK(world.createBodyForEntity(playerId, playerTr, rb, &box));

    // mimic jumping and landing while continuously holding right across tile boundaries
    world.setLinearVelocity(playerId, {5.0f, -12.0f});
    for (int i = 0; i < 60; ++i) {
        const auto vel = world.linearVelocity(playerId);
        world.setLinearVelocity(playerId, {5.0f, vel.y});
        world.step(1.0f / 60.0f, 4);
    }

    const auto hitEnd = world.raycastClosest({6.0f, 1.5f}, {0.0f, -2.0f});
    CHECK(hitEnd.hit);
    CHECK(hitEnd.entity == playerId);
    CHECK(approxEqual(hitEnd.point.y, 0.8f, 0.05f));
}

void testTilemapMergePreservesMismatchedShapes()
{
    kaira::shared::TilemapData tilemap;
    tilemap.width = 3;
    tilemap.height = 1;
    tilemap.tileWidth = 16;
    tilemap.tileHeight = 16;

    kaira::shared::TilesetInfo tileset;
    tileset.tileWidth = 16;
    tileset.tileHeight = 16;

    // tile 0: full 16x16 box
    kaira::shared::TileCollisionShape fullTile;
    fullTile.position = {0.0f, 0.0f};
    fullTile.size = {16.0f, 16.0f};
    tileset.collisions.emplace_back(0, std::vector<kaira::shared::TileCollisionShape>{fullTile});

    // tile 1: bottom-half 16x8 slab (must not merge with tile 0's top edge)
    kaira::shared::TileCollisionShape halfTile;
    halfTile.position = {0.0f, 8.0f};
    halfTile.size = {16.0f, 8.0f};
    tileset.collisions.emplace_back(1, std::vector<kaira::shared::TileCollisionShape>{halfTile});

    tilemap.tilesets.push_back(std::move(tileset));

    kaira::shared::TileLayer layer;
    layer.width = 3;
    layer.height = 1;
    layer.cells = {
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 1, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
    };
    tilemap.tileLayers.push_back(std::move(layer));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));
    CHECK(world.createTilemapBody(200, {}, tilemap, 16.0f));

    // top half of middle tile must remain empty
    const auto missGap = world.raycastClosest({1.5f, 0.5f}, {0.0f, -0.7f});
    CHECK(!missGap.hit);

    // bottom half of middle tile must still collide
    const auto hitSlab = world.raycastClosest({1.5f, 0.0f}, {0.0f, -1.0f});
    CHECK(hitSlab.hit);
    CHECK(hitSlab.entity == 200);
    CHECK(approxEqual(hitSlab.point.y, -0.5f, 0.05f));

    // flanking full tiles must still reach y = 0
    const auto hitLeft = world.raycastClosest({0.5f, 0.5f}, {0.0f, -1.0f});
    CHECK(hitLeft.hit && approxEqual(hitLeft.point.y, 0.0f, 0.05f));
    const auto hitRight = world.raycastClosest({2.5f, 0.5f}, {0.0f, -1.0f});
    CHECK(hitRight.hit && approxEqual(hitRight.point.y, 0.0f, 0.05f));
}

void testTilemapVerticalWallSlideAcrossTileRows()
{
    // reproduces the L-shaped wall seam between a shorter top grass row and a wider dirt block below
    kaira::shared::TilemapData tilemap;
    tilemap.width = 4;
    tilemap.height = 3;
    tilemap.tileWidth = 16;
    tilemap.tileHeight = 16;

    kaira::shared::TilesetInfo tileset;
    tileset.tileWidth = 16;
    tileset.tileHeight = 16;

    kaira::shared::TileCollisionShape fullTile;
    fullTile.position = {0.0f, 0.0f};
    fullTile.size = {16.0f, 16.0f};
    tileset.collisions.emplace_back(0, std::vector<kaira::shared::TileCollisionShape>{fullTile});
    tilemap.tilesets.push_back(std::move(tileset));

    kaira::shared::TileLayer layer;
    layer.width = 4;
    layer.height = 3;
    layer.cells = {
        // row 0: solid on cols 0..1 only
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = -1, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = -1, .flipFlags = 0},
        // row 1: solid on cols 0..3
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        // row 2: solid on cols 0..3
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
    };
    tilemap.tileLayers.push_back(std::move(layer));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, -20.0f}));
    CHECK(world.createTilemapBody(300, {}, tilemap, 16.0f));

    const auto hitWall = world.raycastClosest({-0.5f, -0.5f}, {2.0f, 0.0f});
    CHECK(hitWall.hit);
    CHECK(approxEqual(hitWall.point.x, 0.0f, 0.05f));

    kaira::shared::RigidBody2DComponent rb;
    rb.friction = 0.0f;
    rb.fixedRotation = true;
    kaira::shared::Collider2DComponent box;
    box.shape = kaira::shared::Collider2DShape::Box;
    box.size = {1.0f, 1.0f};

    kaira::shared::Transform2D playerTr;
    playerTr.position = {-0.55f, -0.5f};
    const kaira::shared::EntityId playerId = 301;
    CHECK(world.createBodyForEntity(playerId, playerTr, rb, &box));

    // press continuously right into the x = 0 wall while falling past the row 0 / row 1 seam at y = -1.0
    for (int i = 0; i < 24; ++i) {
        const auto vel = world.linearVelocity(playerId);
        world.setLinearVelocity(playerId, {5.0f, vel.y});
        world.step(1.0f / 60.0f, 4);
    }

    const auto fallen = world.overlapAabb({-1.5f, -5.0f}, {-0.05f, -1.6f});
    CHECK(std::find(fallen.begin(), fallen.end(), playerId) != fallen.end());
    const auto stuckAtSeam = world.overlapAabb({-1.5f, -1.0f}, {-0.05f, 0.5f});
    CHECK(std::find(stuckAtSeam.begin(), stuckAtSeam.end(), playerId) == stuckAtSeam.end());
}

void testTilemapVerticalWallSlideWithDefaultFriction()
{
    kaira::shared::TilemapData tilemap;
    tilemap.width = 4;
    tilemap.height = 3;
    tilemap.tileWidth = 16;
    tilemap.tileHeight = 16;

    kaira::shared::TilesetInfo tileset;
    tileset.tileWidth = 16;
    tileset.tileHeight = 16;

    kaira::shared::TileCollisionShape fullTile;
    fullTile.position = {0.0f, 0.0f};
    fullTile.size = {16.0f, 16.0f};
    tileset.collisions.emplace_back(0, std::vector<kaira::shared::TileCollisionShape>{fullTile});
    tilemap.tilesets.push_back(std::move(tileset));

    kaira::shared::TileLayer layer;
    layer.width = 4;
    layer.height = 3;
    layer.cells = {
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
        {.localId = 0, .tilesetIndex = 0, .flipFlags = 0},
    };
    tilemap.tileLayers.push_back(std::move(layer));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, -20.0f}));
    CHECK(world.createTilemapBody(400, {}, tilemap, 16.0f));

    kaira::shared::RigidBody2DComponent rb;
    rb.friction = 0.3f;
    rb.fixedRotation = true;
    kaira::shared::Collider2DComponent box;
    box.shape = kaira::shared::Collider2DShape::Box;
    box.size = {1.0f, 1.0f};

    // pressing continuously into the vertical wall with default friction must still fall freely
    kaira::shared::Transform2D wallPlayerTr;
    wallPlayerTr.position = {-0.55f, -0.5f};
    const kaira::shared::EntityId wallPlayerId = 401;
    CHECK(world.createBodyForEntity(wallPlayerId, wallPlayerTr, rb, &box));

    for (int i = 0; i < 24; ++i) {
        const auto vel = world.linearVelocity(wallPlayerId);
        world.setLinearVelocity(wallPlayerId, {5.0f, vel.y});
        world.step(1.0f / 60.0f, 4);
    }

    const auto fallen = world.overlapAabb({-1.5f, -5.0f}, {-0.05f, -1.6f});
    CHECK(std::find(fallen.begin(), fallen.end(), wallPlayerId) != fallen.end());
    const auto stuck = world.overlapAabb({-1.5f, -1.2f}, {-0.05f, 0.5f});
    CHECK(std::find(stuck.begin(), stuck.end(), wallPlayerId) == stuck.end());

    // horizontal floor segments must keep friction so a sliding body slows down
    kaira::shared::Transform2D floorPlayerTr;
    floorPlayerTr.position = {1.0f, 0.5f};
    const kaira::shared::EntityId floorPlayerId = 402;
    CHECK(world.createBodyForEntity(floorPlayerId, floorPlayerTr, rb, &box));
    world.setLinearVelocity(floorPlayerId, {4.0f, 0.0f});
    for (int i = 0; i < 24; ++i) {
        world.step(1.0f / 60.0f, 4);
    }
    CHECK(world.linearVelocity(floorPlayerId).x < 3.0f);
}

void testCollisionDebugDraw()
{
    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));

    kaira::shared::Collider2DComponent box;
    box.shape = kaira::shared::Collider2DShape::Box;
    box.size = {2.0f, 2.0f};
    box.hasDebugColor = true;
    box.debugColor = {0.1f, 0.9f, 0.2f, 1.0f};
    CHECK(world.createBodyForEntity(1, {}, box, kaira::runtime::BodyType2D::Static));

    kaira::shared::Collider2DComponent circle;
    circle.shape = kaira::shared::Collider2DShape::Circle;
    circle.radius = 0.5f;
    circle.isTrigger = true;
    CHECK(world.createBodyForEntity(2, {}, circle, kaira::runtime::BodyType2D::Dynamic));

    int lineCount = 0;
    int filledPolyCount = 0;
    int circleOutlineCount = 0;
    int filledCircleCount = 0;
    bool sawTriggerColor = false;
    bool sawCustomBoxColor = false;

    kaira::runtime::CollisionDebugOptions options;
    options.enabled = false;
    options.triggerColor = {1.0f, 0.0f, 1.0f, 1.0f};

    const kaira::runtime::CollisionDebugDrawSink sink{
        .drawLine =
            [&](kaira::shared::Vec2, kaira::shared::Vec2, kaira::shared::Vec4 color) {
                ++lineCount;
                if (approxEqual(color.r, 0.1f) && approxEqual(color.g, 0.9f) && approxEqual(color.b, 0.2f)) {
                    sawCustomBoxColor = true;
                }
            },
        .drawFilledPolygon =
            [&](std::span<const kaira::shared::Vec2>, kaira::shared::Vec4) {
                ++filledPolyCount;
            },
        .drawCircleOutline =
            [&](kaira::shared::Vec2, float, kaira::shared::Vec4 color) {
                ++circleOutlineCount;
                if (approxEqual(color.r, 1.0f) && approxEqual(color.g, 0.0f) && approxEqual(color.b, 1.0f)) {
                    sawTriggerColor = true;
                }
            },
        .drawFilledCircle =
            [&](kaira::shared::Vec2, float, kaira::shared::Vec4) {
                ++filledCircleCount;
            },
    };

    // disabled options must emit nothing
    world.debugDraw(sink, options);
    CHECK(lineCount == 0 && filledPolyCount == 0 && circleOutlineCount == 0 && filledCircleCount == 0);

    options.enabled = true;
    world.debugDraw(sink, options);
    CHECK(filledPolyCount == 1);
    CHECK(filledCircleCount == 1);
    CHECK(circleOutlineCount == 1);
    CHECK(lineCount >= 5); // 4 box edges + 1 circle orientation radius
    CHECK(sawTriggerColor);
    CHECK(sawCustomBoxColor);

    // disabling fill must suppress filled callbacks while keeping outlines
    lineCount = 0;
    filledPolyCount = 0;
    circleOutlineCount = 0;
    filledCircleCount = 0;
    options.drawFill = false;
    world.debugDraw(sink, options);
    CHECK(filledPolyCount == 0 && filledCircleCount == 0);
    CHECK(circleOutlineCount == 1 && lineCount >= 5);
}

void testArea2DSensorOverlap()
{
    kaira::shared::Scene scene;
    auto &area = scene.createEntity("TriggerZone");
    area.transform.position = {0.0f, 0.0f};
    kaira::shared::Area2DComponent areaComp;
    areaComp.monitoring = true;
    area.setComponent(areaComp);
    const auto areaId = area.id;

    auto &areaCol = scene.createEntity("AreaShape", areaId);
    kaira::shared::Collider2DComponent shape;
    shape.shape = kaira::shared::Collider2DShape::Box;
    shape.size = {4.0f, 4.0f};
    shape.isTrigger = false; // Area2D must force sensor mode
    areaCol.setComponent(shape);

    auto &mover = scene.createEntity("Mover");
    mover.transform.position = {0.0f, 1.0f};
    kaira::shared::RigidBody2DComponent rb;
    mover.setComponent(rb);
    const auto moverId = mover.id;

    auto &moverCol = scene.createEntity("MoverShape", moverId);
    kaira::shared::Collider2DComponent moverShape;
    moverShape.shape = kaira::shared::Collider2DShape::Box;
    moverShape.size = {1.0f, 1.0f};
    moverCol.setComponent(moverShape);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(scene));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, -10.0f}));
    bool sensorBegan = false;
    world.setSensorBeginCallback([&](const kaira::runtime::CollisionEvent2D &ev) {
        if (ev.isSensor) {
            sensorBegan = true;
        }
    });
    world.syncFromScene(runtimeScene);
    world.step(1.0f / 60.0f);
    CHECK(sensorBegan);
}

void testCharacterBody2DMoveAndSlide()
{
    kaira::shared::Scene scene;
    auto &floor = scene.createEntity("Floor");
    floor.transform.position = {0.0f, -1.0f};
    floor.setComponent(kaira::shared::StaticBody2DComponent{});
    auto &floorCol = scene.createEntity("FloorShape", floor.id);
    kaira::shared::Collider2DComponent floorShape;
    floorShape.shape = kaira::shared::Collider2DShape::Box;
    floorShape.size = {20.0f, 1.0f};
    floorCol.setComponent(floorShape);

    auto &player = scene.createEntity("Player");
    player.transform.position = {0.0f, 0.5f};
    kaira::shared::CharacterBody2DComponent cb;
    player.setComponent(cb);
    const auto playerId = player.id;
    auto &playerCol = scene.createEntity("PlayerShape", playerId);
    kaira::shared::Collider2DComponent playerShape;
    playerShape.shape = kaira::shared::Collider2DShape::Box;
    playerShape.size = {1.0f, 1.0f};
    playerCol.setComponent(playerShape);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(scene));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));
    world.syncFromScene(runtimeScene);

    const auto result = world.moveAndSlide(playerId, {6.0f, -10.0f}, 0.2f, cb);
    CHECK(result.onFloor);
    CHECK(result.position.x > 0.5f);
    CHECK(result.position.y >= 0.0f - 0.05f);
    CHECK(approxEqual(result.velocity.y, 0.0f, 0.05f));
}

void testAnimatableBodySyncToPhysics()
{
    kaira::shared::Scene scene;
    auto &parent = scene.createEntity("DoorAssembly");
    parent.transform.position = {0.0f, 2.0f};
    const auto parentId = parent.id;

    auto &door = scene.createEntity("DoorLeaf", parentId);
    door.transform.position = {-1.0f, 0.0f};
    kaira::shared::AnimatableBody2DComponent animBody;
    animBody.syncToPhysics = true;
    door.setComponent(animBody);
    const auto doorId = door.id;

    auto &doorCol = scene.createEntity("DoorShape", doorId);
    kaira::shared::Collider2DComponent shape;
    shape.shape = kaira::shared::Collider2DShape::Box;
    shape.size = {2.0f, 1.0f};
    doorCol.setComponent(shape);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(scene));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));
    world.syncFromScene(runtimeScene);

    // initially the door sits at world (-1, 2)
    CHECK(world.raycastClosest({-1.0f, 0.0f}, {0.0f, 4.0f}).hit);
    CHECK(!world.raycastClosest({-4.0f, 0.0f}, {0.0f, 4.0f}).hit);

    // move the door leaf locally to (-4, 0) and sync to physics
    const entt::entity doorHandle = runtimeScene.findEntity(doorId);
    runtimeScene.registry().get<kaira::runtime::TransformComponent>(doorHandle).local.position = {-4.0f, 0.0f};
    runtimeScene.updateWorldTransforms();
    world.syncAnimatableBodies(runtimeScene);
    world.step(1.0f / 60.0f);

    CHECK(!world.raycastClosest({-1.0f, 0.0f}, {0.0f, 4.0f}).hit);
    CHECK(world.raycastClosest({-4.0f, 0.0f}, {0.0f, 4.0f}).hit);

    // disabling syncToPhysics must leave the body where it is
    runtimeScene.registry().get<kaira::runtime::AnimatableBody2DComponent>(doorHandle).syncToPhysics = false;
    runtimeScene.registry().get<kaira::runtime::TransformComponent>(doorHandle).local.position = {3.0f, 0.0f};
    runtimeScene.updateWorldTransforms();
    world.syncAnimatableBodies(runtimeScene);
    world.step(1.0f / 60.0f);

    CHECK(world.raycastClosest({-4.0f, 0.0f}, {0.0f, 4.0f}).hit);
    CHECK(!world.raycastClosest({3.0f, 0.0f}, {0.0f, 4.0f}).hit);
}

void testArea2DSyncToPhysics()
{
    kaira::shared::Scene scene;
    auto &area = scene.createEntity("MovingHazard");
    area.transform.position = {0.0f, 0.0f};
    area.setComponent(kaira::shared::Area2DComponent{});
    const auto areaId = area.id;

    auto &areaCol = scene.createEntity("HazardShape", areaId);
    kaira::shared::Collider2DComponent shape;
    shape.shape = kaira::shared::Collider2DShape::Box;
    shape.size = {2.0f, 1.0f};
    areaCol.setComponent(shape);

    auto &visitor = scene.createEntity("Visitor");
    visitor.transform.position = {5.0f, 0.0f};
    visitor.setComponent(kaira::shared::CharacterBody2DComponent{});
    auto &visitorCol = scene.createEntity("VisitorShape", visitor.id);
    kaira::shared::Collider2DComponent vShape;
    vShape.shape = kaira::shared::Collider2DShape::Circle;
    vShape.radius = 0.5f;
    visitorCol.setComponent(vShape);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(scene));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, 0.0f}));
    int beginCount = 0;
    world.setSensorBeginCallback([&](const kaira::runtime::CollisionEvent2D &ev) {
        if (ev.isSensor) {
            ++beginCount;
        }
    });
    world.syncFromScene(runtimeScene);

    world.step(1.0f / 60.0f);
    CHECK(beginCount == 0);

    // move the Area2D onto the visitor and sync transforms into Box2D
    const entt::entity areaHandle = runtimeScene.findEntity(areaId);
    runtimeScene.registry().get<kaira::runtime::TransformComponent>(areaHandle).local.position = {5.0f, 0.0f};
    runtimeScene.updateWorldTransforms();
    world.syncAnimatableBodies(runtimeScene);
    world.step(1.0f / 60.0f);
    CHECK(beginCount == 1);
}

void testCharacterBodyDepenetratesRisingPlatform()
{
    kaira::shared::Scene scene;
    auto &plat = scene.createEntity("Platform");
    plat.transform.position = {0.0f, 0.0f};
    plat.setComponent(kaira::shared::AnimatableBody2DComponent{});
    const kaira::shared::EntityId platId = plat.id;
    auto &platCol = scene.createEntity("PlatformShape", platId);
    kaira::shared::Collider2DComponent pShape;
    pShape.shape = kaira::shared::Collider2DShape::Box;
    pShape.size = {4.0f, 0.6f};
    platCol.setComponent(pShape);

    auto &player = scene.createEntity("Player");
    // resting on top of the platform (0.3 + 0.5 = 0.8)
    player.transform.position = {0.0f, 0.8f};
    kaira::shared::CharacterBody2DComponent charComp;
    charComp.motionMode = kaira::shared::CharacterBody2DMotionMode::Grounded;
    player.setComponent(charComp);
    const kaira::shared::EntityId playerId = player.id;
    auto &playerCol = scene.createEntity("PlayerShape", player.id);
    kaira::shared::Collider2DComponent cShape;
    cShape.shape = kaira::shared::Collider2DShape::Box;
    cShape.size = {0.8f, 1.0f};
    playerCol.setComponent(cShape);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(scene));

    kaira::runtime::PhysicsWorld2D world;
    CHECK(world.init({0.0f, -20.0f}));
    world.syncFromScene(runtimeScene);

    // rise the platform upward into the player across several frames
    const entt::entity platHandle = runtimeScene.findEntity(platId);
    float lastPlayerY = 0.8f;
    for (int i = 1; i <= 15; ++i) {
        const float platY = 0.08f * static_cast<float>(i);
        runtimeScene.registry().get<kaira::runtime::TransformComponent>(platHandle).local.position = {0.0f, platY};
        runtimeScene.updateWorldTransforms();
        world.syncAnimatableBodies(runtimeScene);
        world.step(1.0f / 60.0f);

        const auto moveRes = world.moveAndSlide(playerId, {0.0f, -4.0f}, 1.0f / 60.0f, charComp);
        CHECK(moveRes.onFloor);
        // player bottom (y - 0.5) must stay at or above platform top (platY + 0.3)
        CHECK(moveRes.position.y >= platY + 0.8f - 0.01f);
        lastPlayerY = moveRes.position.y;
    }
    CHECK(lastPlayerY >= 1.99f);
}

} // namespace

int main()
{
    testInitGravityAndLifecycle();
    testRaycastAndOverlap();
    testDynamicVelocityAndStep();
    testRigidBodySyncFromScene();
    testParentedRigidBodyUsesWorldTransform();
    testIsGrounded();
    testTilemapLandingSlideAcrossSeams();
    testTilemapMergePreservesMismatchedShapes();
    testTilemapVerticalWallSlideAcrossTileRows();
    testTilemapVerticalWallSlideWithDefaultFriction();
    testCollisionDebugDraw();
    testArea2DSensorOverlap();
    testCharacterBody2DMoveAndSlide();
    testAnimatableBodySyncToPhysics();
    testArea2DSyncToPhysics();
    testCharacterBodyDepenetratesRisingPlatform();
    return g_failures == 0 ? 0 : 1;
}
