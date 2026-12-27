// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/physics_world.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{

bool approxEqual(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

int gFailures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++gFailures;
    }
}

} // namespace

int main()
{
    kaira::shared::Scene sharedScene;
    auto &player = sharedScene.createEntity("Player");
    player.transform.position = {1.0f, 2.0f};
    player.setComponent(kaira::shared::SpriteComponent{});
    const auto playerId = player.id;

    auto &enemy = sharedScene.createEntity("Enemy");
    enemy.transform.position = {10.0f, 0.0f};
    const auto enemyId = enemy.id;

    kaira::runtime::RuntimeScene runtimeScene;
    check(runtimeScene.instantiate(sharedScene), "instantiate scene");

    const entt::entity playerHandle = runtimeScene.findEntity(playerId);
    const entt::entity enemyHandle = runtimeScene.findEntity(enemyId);
    check(playerHandle != entt::null, "player entity exists");
    check(enemyHandle != entt::null, "enemy entity exists");

    kaira::runtime::ScriptEngine scripts;
    std::vector<std::string> logs;
    std::vector<std::string> errors;
    scripts.setLogCallback([&logs, &errors](kaira::runtime::ScriptLogLevel level, const std::string &msg) {
        if (level == kaira::runtime::ScriptLogLevel::Error) {
            errors.push_back(msg);
        } else {
            logs.push_back(msg);
        }
    });
    check(scripts.init(), "init script engine");

    const std::string playerScript = R"lua(
speed = 5.0
function onReady()
    local x, y = node:getPosition()
    node:setPosition(x + 2.0, y)
    log("ready:" .. node:getName())
end
function onUpdate(dt)
    local x, y = node:getPosition()
    node:setPosition(x + speed * dt, y)
end
function onFixedUpdate(fixedDt)
    local x, y = node:getPosition()
    node:setPosition(x, y + fixedDt)
end
function onDestroy()
    log("destroy:" .. node:getName())
end
)lua";

    const std::string enemyScript = R"lua(
speed = 100.0
function onReady()
    local other = scene.findNode(1)
    if other then
        log("found:" .. other:getName())
    end
end
)lua";

    check(scripts.loadScriptString(runtimeScene, playerHandle, playerScript, "player.lua"), "load player script");
    check(scripts.loadScriptString(runtimeScene, enemyHandle, enemyScript, "enemy.lua"), "load enemy script");
    check(scripts.activeScriptCount() == 2, "two active scripts");

    const auto &afterReady = runtimeScene.registry().get<kaira::runtime::TransformComponent>(playerHandle);
    check(approxEqual(afterReady.local.position.x, 3.0f), "onReady moved player x to 3");

    scripts.update(0.5);
    scripts.fixedUpdate(0.25);

    const auto &afterUpdate = runtimeScene.registry().get<kaira::runtime::TransformComponent>(playerHandle);
    check(approxEqual(afterUpdate.local.position.x, 5.5f), "onUpdate isolated per-entity speed");
    check(approxEqual(afterUpdate.local.position.y, 2.25f), "onFixedUpdate updated player y");

    // syntax error should be caught and logged without crashing
    check(!scripts.loadScriptString(runtimeScene, enemyHandle, "function broken(", "broken.lua"), "invalid lua fails cleanly");
    check(!errors.empty(), "syntax error routed as ScriptLogLevel::Error");

    // exported property extraction and per-entity override injection
    const std::string exportedScript = R"lua(
exports = {
    speed = { type = "float", default = 10.0, min = 0.0, max = 100.0, step = 1.0 },
    lives = 3,
    tint = { type = "color", default = { 1.0, 0.5, 0.25, 1.0 } },
    mode = { type = "string", default = "normal", enum = { "normal", "fast" } },
    enabled = true,
}

function onReady()
    local x, y = node:getPosition()
    node:setPosition(x + props.speed, y + props.lives)
    log("mode:" .. props.mode .. ":enabled:" .. tostring(props.enabled))
end
)lua";

    const auto extracted = kaira::runtime::extractScriptExports(exportedScript, "exported.lua");
    check(extracted.ok, "extractScriptExports succeeds");
    check(extracted.exports.size() == 5, "extracted 5 exported properties");

    // call syntax `exports { ... }` should work as well as assignment syntax
    const auto callSyntax = kaira::runtime::extractScriptExports(
        R"lua(
exports {
    moveSpeed = { type = "float", default = 280.0, min = 0.0, max = 1000.0, step = 10.0 }
}
)lua",
        "call_syntax.lua");
    check(callSyntax.ok, "extractScriptExports supports exports { ... } syntax");
    check(callSyntax.exports.size() == 1 && callSyntax.exports[0].name == "moveSpeed", "extracted moveSpeed from call syntax");

    // verify sandbox catches runaway top-level loops
    const auto runaway = kaira::runtime::extractScriptExports("while true do end", "loop.lua");
    check(!runaway.ok, "instruction hook aborts infinite loop during inspection");

    const entt::entity overrideEntity = runtimeScene.registry().create();
    runtimeScene.registry().emplace<kaira::runtime::TransformComponent>(overrideEntity);
    kaira::runtime::ScriptComponent overrideScript;
    overrideScript.scriptPath = "exported.lua";
    overrideScript.properties.push_back({"speed", 25.0f});
    overrideScript.properties.push_back({"mode", std::string{"fast"}});
    runtimeScene.registry().emplace<kaira::runtime::ScriptComponent>(overrideEntity, overrideScript);

    check(scripts.loadScriptString(runtimeScene, overrideEntity, exportedScript, "exported.lua"), "load exported script with overrides");
    const auto &overrideTr = runtimeScene.registry().get<kaira::runtime::TransformComponent>(overrideEntity);
    check(approxEqual(overrideTr.local.position.x, 25.0f), "override speed injected into props");
    check(approxEqual(overrideTr.local.position.y, 3.0f), "default lives merged into props");

    scripts.clearScene();
    check(scripts.activeScriptCount() == 0, "clearScene removes all instances");

    bool sawReady = false;
    bool sawFound = false;
    bool sawDestroy = false;
    bool sawModeOverride = false;
    for (const auto &entry : logs) {
        if (entry == "ready:Player") {
            sawReady = true;
        }
        if (entry == "found:Player") {
            sawFound = true;
        }
        if (entry == "destroy:Player") {
            sawDestroy = true;
        }
        if (entry == "mode:fast:enabled:true") {
            sawModeOverride = true;
        }
    }
    check(sawReady, "logged ready:Player");
    check(sawFound, "logged found:Player");
    check(sawDestroy, "logged destroy:Player");
    check(sawModeOverride, "logged mode:fast:enabled:true");

    // physics bindings: velocity, gravity, and raycast
    kaira::shared::Scene physSharedScene;
    auto &ground = physSharedScene.createEntity("Ground");
    ground.transform.position = {0.0f, 0.0f};
    kaira::shared::StaticBody2DComponent groundBody;
    ground.setComponent(groundBody);
    const auto groundId = ground.id;
    auto &groundCol = physSharedScene.createEntity("GroundCollider", groundId);
    kaira::shared::Collider2DComponent groundCollider;
    groundCollider.shape = kaira::shared::Collider2DShape::Box;
    groundCollider.size = {10.0f, 1.0f};
    groundCol.setComponent(groundCollider);
    const auto groundColId = groundCol.id;

    auto &jumper = physSharedScene.createEntity("Jumper");
    jumper.transform.position = {0.0f, 2.0f};
    kaira::shared::RigidBody2DComponent jumperBody;
    jumper.setComponent(jumperBody);
    const auto jumperId = jumper.id;
    auto &jumperCol = physSharedScene.createEntity("JumperCollider", jumperId);
    kaira::shared::Collider2DComponent jumperCollider;
    jumperCollider.shape = kaira::shared::Collider2DShape::Box;
    jumperCollider.size = {1.0f, 1.0f};
    jumperCol.setComponent(jumperCollider);

    kaira::runtime::RuntimeScene physScene;
    check(physScene.instantiate(physSharedScene), "instantiate physics scene");
    kaira::runtime::PhysicsWorld2D physics;
    check(physics.init({0.0f, -9.81f}), "init physics world");
    physics.syncFromScene(physScene);
    scripts.setPhysics(&physics);

    const entt::entity jumperHandle = physScene.findEntity(jumperId);
    const std::string physicsScript = R"lua(
function onReady()
    local gx, gy = physics.getGravity()
    log("gravity:" .. tostring(gx) .. "," .. tostring(gy))
    physics.setGravity(0.0, -12.0)

    local hit = physics.raycast(0.0, 1.4, 0.0, -2.0)
    if hit then
        log("hit:" .. tostring(hit.entity))
        node:setVelocity(3.0, 8.0)
    end

    local miss = physics.raycast(50.0, 50.0, 0.0, -1.0)
    if miss == nil then
        log("miss:nil")
    end

    local vx, vy = node:getVelocity()
    log("vel:" .. tostring(vx) .. "," .. tostring(vy))

    log("groundedDefault:" .. tostring(node:isGrounded()))
    log("groundedFar:" .. tostring(node:isGrounded(1.2)))
end
)lua";

    check(scripts.loadScriptString(physScene, jumperHandle, physicsScript, "physics.lua"), "load physics script");
    check(approxEqual(physics.gravity().y, -12.0f), "physics.setGravity updated world gravity");
    const auto vel = physics.linearVelocity(jumperId);
    check(approxEqual(vel.x, 3.0f) && approxEqual(vel.y, 8.0f), "node:setVelocity updated body velocity");

    bool sawHit = false;
    bool sawMiss = false;
    bool sawGroundedDefault = false;
    bool sawGroundedFar = false;
    for (const auto &entry : logs) {
        if (entry == "hit:" + std::to_string(groundColId)) {
            sawHit = true;
        }
        if (entry == "miss:nil") {
            sawMiss = true;
        }
        if (entry == "groundedDefault:false") {
            sawGroundedDefault = true;
        }
        if (entry == "groundedFar:true") {
            sawGroundedFar = true;
        }
    }
    check(sawHit, "physics.raycast hit ground entity");
    check(sawMiss, "physics.raycast returned nil on miss");
    check(sawGroundedDefault, "node:isGrounded() returned false when airborne");
    check(sawGroundedFar, "node:isGrounded(1.2) returned true when ground is within distance");

    scripts.clearScene();
    scripts.setPhysics(nullptr);
    physics.shutdown();

    // test Area2D onAreaEnter / onAreaExit callback dispatch (with child Collider2D entities)
    kaira::shared::Scene areaSharedScene;
    auto &zone = areaSharedScene.createEntity("SensorZone");
    zone.transform.position = {0.0f, 0.0f};
    kaira::shared::Area2DComponent areaComp;
    areaComp.monitoring = true;
    zone.setComponent(areaComp);
    const auto zoneId = zone.id;

    auto &zoneCol = areaSharedScene.createEntity("ZoneShape", zoneId);
    kaira::shared::Collider2DComponent zoneShape;
    zoneShape.shape = kaira::shared::Collider2DShape::Box;
    zoneShape.size = {4.0f, 4.0f};
    zoneCol.setComponent(zoneShape);

    auto &visitor = areaSharedScene.createEntity("Visitor");
    visitor.transform.position = {0.0f, 0.0f};
    kaira::shared::RigidBody2DComponent visitorRb;
    visitorRb.gravityScale = 0.0f;
    visitor.setComponent(visitorRb);
    const auto visitorId = visitor.id;

    auto &visitorCol = areaSharedScene.createEntity("VisitorShape", visitorId);
    kaira::shared::Collider2DComponent visitorShape;
    visitorShape.shape = kaira::shared::Collider2DShape::Box;
    visitorShape.size = {1.0f, 1.0f};
    visitorCol.setComponent(visitorShape);

    kaira::runtime::RuntimeScene areaScene;
    check(areaScene.instantiate(areaSharedScene), "instantiate area scene");
    kaira::runtime::PhysicsWorld2D areaPhysics;
    check(areaPhysics.init({0.0f, 0.0f}), "init area physics world");
    areaPhysics.setSensorBeginCallback([&scripts](const kaira::runtime::CollisionEvent2D &ev) {
        if (ev.isSensor) {
            scripts.notifyAreaEnter(ev.entityA, ev.entityB);
        }
    });
    areaPhysics.setSensorEndCallback([&scripts](const kaira::runtime::CollisionEvent2D &ev) {
        if (ev.isSensor) {
            scripts.notifyAreaExit(ev.entityA, ev.entityB);
        }
    });
    areaPhysics.syncFromScene(areaScene);
    scripts.setPhysics(&areaPhysics);

    const entt::entity zoneHandle = areaScene.findEntity(zoneId);
    const std::string areaScript = R"lua(
function onAreaEnter(other)
    log("area_enter:" .. other:getName())
end
function onAreaExit(other)
    log("area_exit:" .. other:getName())
end
)lua";
    check(scripts.loadScriptString(areaScene, zoneHandle, areaScript, "area.lua"), "load area script");

    areaPhysics.step(1.0f / 60.0f, 4);
    areaPhysics.setLinearVelocity(visitorId, {50.0f, 0.0f});
    for (int i = 0; i < 20; ++i) {
        areaPhysics.step(1.0f / 60.0f, 4);
    }

    bool sawAreaEnter = false;
    bool sawAreaExit = false;
    for (const auto &entry : logs) {
        if (entry == "area_enter:Visitor") {
            sawAreaEnter = true;
        }
        if (entry == "area_exit:Visitor") {
            sawAreaExit = true;
        }
    }
    check(sawAreaEnter, "onAreaEnter invoked with owning Visitor entity");
    check(sawAreaExit, "onAreaExit invoked with owning Visitor entity");

    scripts.clearScene();
    scripts.setPhysics(nullptr);
    areaPhysics.shutdown();

    scripts.shutdown();
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
