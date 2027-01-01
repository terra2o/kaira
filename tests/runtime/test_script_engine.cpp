// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "input_state.hpp"
#include "kaira/runtime/audio_engine.hpp"
#include "kaira/runtime/input.hpp"
#include "kaira/runtime/physics_world.hpp"
#include "kaira/runtime/property_animation.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_api.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/sprite_animation.hpp"
#include "kaira/runtime/tween.hpp"
#include "kaira/shared/scene_serializer.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <utility>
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
    local x, y = entity:getPosition()
    entity:setPosition(x + 2.0, y)
    log("ready:" .. entity:getName())
end
function onUpdate(dt)
    local x, y = entity:getPosition()
    entity:setPosition(x + speed * dt, y)
end
function onFixedUpdate(fixedDt)
    local x, y = entity:getPosition()
    entity:setPosition(x, y + fixedDt)
end
function onDestroy()
    log("destroy:" .. entity:getName())
end
)lua";

    const std::string enemyScript = R"lua(
speed = 100.0
function onReady()
    local other = scene.findEntity(1)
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
    local x, y = entity:getPosition()
    entity:setPosition(x + props.speed, y + props.lives)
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
        entity:setVelocity(3.0, 8.0)
    end

    local miss = physics.raycast(50.0, 50.0, 0.0, -1.0)
    if miss == nil then
        log("miss:nil")
    end

    local vx, vy = entity:getVelocity()
    log("vel:" .. tostring(vx) .. "," .. tostring(vy))

    log("groundedDefault:" .. tostring(entity:isGrounded()))
    log("groundedFar:" .. tostring(entity:isGrounded(1.2)))
end
)lua";

    check(scripts.loadScriptString(physScene, jumperHandle, physicsScript, "physics.lua"), "load physics script");
    check(approxEqual(physics.gravity().y, -12.0f), "physics.setGravity updated world gravity");
    const auto vel = physics.linearVelocity(jumperId);
    check(approxEqual(vel.x, 3.0f) && approxEqual(vel.y, 8.0f), "entity:setVelocity updated body velocity");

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
    check(sawGroundedDefault, "entity:isGrounded() returned false when airborne");
    check(sawGroundedFar, "entity:isGrounded(1.2) returned true when ground is within distance");

    scripts.clearScene();
    scripts.setPhysics(nullptr);
    physics.shutdown();

    // test Lua signals (entity:connect, entity:disconnect, entity:emit, scene.findEntityByName, and SignalEntityRef -> Entity)
    kaira::shared::Scene sigSharedScene;
    auto &pad = sigSharedScene.createEntity("Pad");
    const auto padId = pad.id;
    auto &hero = sigSharedScene.createEntity("Hero");
    const auto heroId = hero.id;

    kaira::runtime::RuntimeScene sigScene;
    check(sigScene.instantiate(sigSharedScene), "instantiate signal scene");
    kaira::runtime::SignalDispatcher signalDispatcher;
    scripts.setSignalDispatcher(&signalDispatcher);

    const entt::entity heroHandle = sigScene.findEntity(heroId);
    const std::string signalScript = R"lua(
local connId = nil
function onReady()
    local padNode = scene.findEntityByName("Pad")
    if not padNode then
        log("sig:no_pad")
        return
    end
    connId = padNode:connect("body_entered", function(body)
        log("sig_enter:" .. body:getName())
    end)
    padNode:connect("custom", function(label, amount)
        log("sig_custom:" .. tostring(label) .. ":" .. tostring(amount))
    end)
    padNode:emit("custom", "gold", 3)
    padNode:disconnect(connId)
    log("sig_missing:" .. tostring(scene.findEntityByName("DoesNotExist")))
end
)lua";
    check(scripts.loadScriptString(sigScene, heroHandle, signalScript, "signals.lua"), "load signal script");

    const kaira::runtime::SignalArg heroRef = kaira::runtime::SignalEntityRef{heroId};
    signalDispatcher.emitSignal(padId, "body_entered", std::span<const kaira::runtime::SignalArg>(&heroRef, 1));

    // reconnect from C++ check that disconnected Lua listener did not fire
    bool sawCustom = false;
    bool sawMissing = false;
    bool sawEnterAfterDisconnect = false;
    for (const auto &entry : logs) {
        if (entry == "sig_custom:gold:3") {
            sawCustom = true;
        }
        if (entry == "sig_missing:nil") {
            sawMissing = true;
        }
        if (entry == "sig_enter:Hero") {
            sawEnterAfterDisconnect = true;
        }
    }
    check(sawCustom, "entity:emit delivered custom signal args");
    check(sawMissing, "scene.findEntityByName returned nil for missing entity");
    check(!sawEnterAfterDisconnect, "disconnected Lua signal callback did not fire");

    // verify active Lua callback receives Entity userdata for SignalEntityRef and C++ listeners survive clearScene
    int cppListenerCalls = 0;
    const auto cppConnId = signalDispatcher.connect(padId, "body_entered", [&cppListenerCalls](std::span<const kaira::runtime::SignalArg>) {
        ++cppListenerCalls;
    });
    const std::string enterScript = R"lua(
function onReady()
    local padNode = scene.findEntityByName("Pad")
    padNode:connect("body_entered", function(body)
        log("sig_active_enter:" .. body:getName())
    end)
end
)lua";
    check(scripts.loadScriptString(sigScene, heroHandle, enterScript, "signals_enter.lua"), "load active enter script");
    signalDispatcher.emitSignal(padId, "body_entered", std::span<const kaira::runtime::SignalArg>(&heroRef, 1));

    bool sawActiveEnter = false;
    for (const auto &entry : logs) {
        if (entry == "sig_active_enter:Hero") {
            sawActiveEnter = true;
        }
    }
    check(sawActiveEnter, "Lua signal callback received Entity userdata for SignalEntityRef");
    check(cppListenerCalls == 1, "C++ signal listener invoked");

    scripts.clearScene();
    check(signalDispatcher.connectionCount() == 1, "clearScene cleared only Lua signal connections");
    signalDispatcher.emitSignal(padId, "body_entered", std::span<const kaira::runtime::SignalArg>(&heroRef, 1));
    check(cppListenerCalls == 2, "C++ signal listener survived clearScene");
    check(signalDispatcher.disconnect(cppConnId), "disconnect C++ signal listener");

    // test Area2D physics sensor -> SignalDispatcher -> Lua body_entered / body_exited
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
    const auto emitAreaSignal = [&areaScene, &signalDispatcher](const kaira::runtime::CollisionEvent2D &ev, const char *signalName) {
        if (!ev.isSensor) {
            return;
        }
        auto resolveOwner = [&areaScene](entt::entity entity) {
            auto &registry = areaScene.registry();
            entt::entity current = entity;
            for (int depth = 0; depth < 32 && current != entt::null && registry.valid(current); ++depth) {
                if (registry.any_of<kaira::runtime::Area2DComponent,
                                    kaira::runtime::CharacterBody2DComponent,
                                    kaira::runtime::RigidBody2DComponent,
                                    kaira::runtime::StaticBody2DComponent,
                                    kaira::runtime::AnimatableBody2DComponent>(current)) {
                    return current;
                }
                const auto *hierarchy = registry.try_get<kaira::runtime::HierarchyComponent>(current);
                if (!hierarchy || hierarchy->parent == kaira::shared::kInvalidEntityId) {
                    break;
                }
                current = areaScene.findEntity(hierarchy->parent);
            }
            return entity;
        };
        const entt::entity areaOwner = resolveOwner(areaScene.findEntity(ev.entityA));
        const entt::entity visitorOwner = resolveOwner(areaScene.findEntity(ev.entityB));
        const auto *areaOwnerId = areaScene.registry().try_get<kaira::runtime::IdComponent>(areaOwner);
        const auto *visitorOwnerId = areaScene.registry().try_get<kaira::runtime::IdComponent>(visitorOwner);
        if (!areaOwnerId || !visitorOwnerId) {
            return;
        }
        const kaira::runtime::SignalArg arg = kaira::runtime::SignalEntityRef{visitorOwnerId->id};
        signalDispatcher.emitSignal(areaOwnerId->id, signalName, std::span<const kaira::runtime::SignalArg>(&arg, 1));
    };
    areaPhysics.setSensorBeginCallback([&emitAreaSignal](const kaira::runtime::CollisionEvent2D &ev) {
        emitAreaSignal(ev, "body_entered");
    });
    areaPhysics.setSensorEndCallback([&emitAreaSignal](const kaira::runtime::CollisionEvent2D &ev) {
        emitAreaSignal(ev, "body_exited");
    });
    areaPhysics.syncFromScene(areaScene);
    scripts.setPhysics(&areaPhysics);

    const entt::entity zoneHandle = areaScene.findEntity(zoneId);
    const std::string areaScript = R"lua(
function onReady()
    entity:connect("body_entered", function(other)
        log("area_enter:" .. other:getName())
    end)
    entity:connect("body_exited", function(other)
        log("area_exit:" .. other:getName())
    end)
end
)lua";
    check(scripts.loadScriptString(areaScene, zoneHandle, areaScript, "area.lua"), "load area signal script");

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
    check(sawAreaEnter, "body_entered signal invoked with owning Visitor entity");
    check(sawAreaExit, "body_exited signal invoked with owning Visitor entity");

    scripts.clearScene();
    check(signalDispatcher.connectionCount() == 0, "clearScene cleared area signal connections");
    scripts.setPhysics(nullptr);
    areaPhysics.shutdown();

    // test persistent SignalConnectionsComponent binding (including oneShot)
    kaira::shared::Scene authoredSigScene;
    auto &switchNode = authoredSigScene.createEntity("Switch");
    const auto switchId = switchNode.id;
    auto &lampNode = authoredSigScene.createEntity("Lamp");
    const auto lampId = lampNode.id;
    authoredSigScene.findEntity(switchId)->signalConnections.push_back(kaira::shared::SignalConnection{
        .signal = "flipped",
        .target = lampId,
        .method = "onSwitchFlipped",
        .oneShot = true,
    });

    kaira::runtime::RuntimeScene runtimeAuthoredScene;
    check(runtimeAuthoredScene.instantiate(authoredSigScene), "instantiate authored signal scene");
    const entt::entity lampHandle = runtimeAuthoredScene.findEntity(lampId);
    const std::string lampScript = R"lua(
function onSwitchFlipped(state)
    log("lamp_flipped:" .. tostring(state))
end
)lua";
    check(scripts.loadScriptString(runtimeAuthoredScene, lampHandle, lampScript, "lamp.lua"), "load lamp script");
    scripts.bindSignalConnections(runtimeAuthoredScene);

    const kaira::runtime::SignalArg onArg = true;
    signalDispatcher.emitSignal(switchId, "flipped", std::span<const kaira::runtime::SignalArg>(&onArg, 1));
    signalDispatcher.emitSignal(switchId, "flipped", std::span<const kaira::runtime::SignalArg>(&onArg, 1));

    int lampCalls = 0;
    for (const auto &entry : logs) {
        if (entry == "lamp_flipped:true") {
            ++lampCalls;
        }
    }
    check(lampCalls == 1, "oneShot authored signal_conn invoked target method exactly once");
    check(signalDispatcher.connectionCount() == 0, "oneShot authored signal_conn disconnected after firing");

    scripts.clearScene();

    // sprite animation bindings and animation_finished signal delivery to Lua
    kaira::shared::Scene animSharedScene;
    auto &actor = animSharedScene.createEntity("Actor");
    actor.setComponent(kaira::shared::SpriteComponent{});
    kaira::shared::AnimatedSprite2DComponent actorAnim;
    actorAnim.columns = 2;
    actorAnim.rows = 1;
    actorAnim.defaultClip = "swing";
    actorAnim.autoplay = false;
    actorAnim.clips.push_back({"swing", 0, 1, 10.0f, false});
    actor.setComponent(actorAnim);
    const auto actorId = actor.id;

    kaira::runtime::RuntimeScene animRuntimeScene;
    check(animRuntimeScene.instantiate(animSharedScene), "instantiate animation script scene");
    const entt::entity actorHandle = animRuntimeScene.findEntity(actorId);
    const std::string actorScript = R"lua(
function onReady()
    entity:connect("animation_finished", function(clipName)
        log("anim_done:" .. clipName)
    end)
    local ok = entity:playAnimation("swing")
    log("anim_started:" .. tostring(ok) .. ":" .. tostring(entity:getAnimation()) .. ":" .. tostring(entity:isAnimationPlaying()))
end
)lua";
    check(scripts.loadScriptString(animRuntimeScene, actorHandle, actorScript, "actor.lua"), "load actor animation script");
    kaira::runtime::updateSpriteAnimations(animRuntimeScene, 0.5, &signalDispatcher);

    bool sawAnimStarted = false;
    bool sawAnimDone = false;
    for (const auto &entry : logs) {
        if (entry == "anim_started:true:swing:true") {
            sawAnimStarted = true;
        }
        if (entry == "anim_done:swing") {
            sawAnimDone = true;
        }
    }
    check(sawAnimStarted, "Lua playAnimation/getAnimation/isAnimationPlaying worked");
    check(sawAnimDone, "Lua received animation_finished signal");

    scripts.clearScene();
    scripts.setSignalDispatcher(nullptr);

    // property animation bindings and live script property sync
    kaira::shared::Scene propAnimShared;
    auto &propActor = propAnimShared.createEntity("PropActor");
    propActor.setComponent(kaira::shared::ScriptComponent{"", {{"power", 1.0f}}});
    kaira::shared::AnimationPlayerComponent propPlayer;
    kaira::shared::PropertyAnimationClip boostClip;
    boostClip.name = "boost";
    boostClip.duration = 1.0f;
    boostClip.loop = false;
    boostClip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 0,
        .propertyPath = "script.power",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, 1.0f}, {1.0f, 9.0f}},
    });
    propPlayer.clips.push_back(std::move(boostClip));
    propActor.setComponent(std::move(propPlayer));
    const auto propActorId = propActor.id;

    kaira::runtime::RuntimeScene propAnimRuntime;
    check(propAnimRuntime.instantiate(propAnimShared), "instantiate property animation script scene");
    const entt::entity propActorHandle = propAnimRuntime.findEntity(propActorId);
    scripts.setSignalDispatcher(&signalDispatcher);
    const std::string propActorScript = R"lua(
function onReady()
    entity:connect("property_animation_finished", function(clipName)
        log("prop_done:" .. clipName .. ":" .. tostring(props.power))
    end)
    local ok = entity:playPropertyAnimation("boost")
    log("prop_started:" .. tostring(ok))
    entity:seekPropertyAnimation(0.5)
    log("prop_seek:" .. tostring(props.power))
end
)lua";
    check(scripts.loadScriptString(propAnimRuntime, propActorHandle, propActorScript, "prop_actor.lua"), "load prop actor script");
    kaira::runtime::updatePropertyAnimations(propAnimRuntime, 1.0, &scripts, &signalDispatcher);

    bool sawPropStarted = false;
    bool sawPropSeek = false;
    bool sawPropDone = false;
    for (const auto &entry : logs) {
        if (entry == "prop_started:true") {
            sawPropStarted = true;
        }
        if (entry.starts_with("prop_seek:5")) {
            sawPropSeek = true;
        }
        if (entry.starts_with("prop_done:boost:9")) {
            sawPropDone = true;
        }
    }
    check(sawPropStarted, "Lua playPropertyAnimation worked");
    check(sawPropSeek, "Lua seekPropertyAnimation updated props.power live");
    check(sawPropDone, "Lua received property_animation_finished with updated props.power");

    scripts.clearScene();
    scripts.setSignalDispatcher(nullptr);

    // entity:setPosition must teleport the underlying Box2D body so moveAndSlide does not snap back
    kaira::shared::Scene tpSceneShared;
    auto &tpActor = tpSceneShared.createEntity("Teleporter");
    tpActor.transform.position = {5.0f, 3.0f};
    tpActor.setComponent(kaira::shared::CharacterBody2DComponent{});
    const auto tpActorId = tpActor.id;
    auto &tpCol = tpSceneShared.createEntity("TpCollider", tpActorId);
    kaira::shared::Collider2DComponent tpShape;
    tpShape.shape = kaira::shared::Collider2DShape::Circle;
    tpShape.radius = 0.5f;
    tpCol.setComponent(tpShape);

    kaira::runtime::RuntimeScene tpRuntime;
    check(tpRuntime.instantiate(tpSceneShared), "instantiate teleport scene");
    kaira::runtime::PhysicsWorld2D tpPhysics;
    check(tpPhysics.init({0.0f, 0.0f}), "init teleport physics");
    tpPhysics.syncFromScene(tpRuntime);
    scripts.setPhysics(&tpPhysics);

    const entt::entity tpHandle = tpRuntime.findEntity(tpActorId);
    check(scripts.loadScriptString(tpRuntime,
                                   tpHandle,
                                   R"lua(
function onReady()
    entity:setPosition(0.0, -4.0)
    entity:moveAndSlide(0.0, 0.0, 0.016)
    local x, y = entity:getPosition()
    log(string.format("tp:%.2f:%.2f", x, y))
end
)lua",
                                   "tp.lua"),
          "load teleport script");
    bool sawTeleported = false;
    for (const auto &entry : logs) {
        if (entry == "tp:0.00:-4.00") {
            sawTeleported = true;
        }
    }
    check(sawTeleported, "entity:setPosition updates physics body before moveAndSlide");
    scripts.clearScene();
    scripts.setPhysics(nullptr);
    tpPhysics.shutdown();

    // lua ui module must gracefully handle an unset UiContext
    logs.clear();
    check(scripts.loadScriptString(tpRuntime,
                                   tpHandle,
                                   R"lua(
function onReady()
    local h = ui.loadMemory("<rml><body>x</body></rml>")
    local sub = ui.on("evt", function() end)
    local created = ui.createModel("m")
    local exists = ui.hasModel("m")
    local setOk = ui.set("m", "k", 1)
    local val = ui.get("m", "k")
    log("ui:" .. tostring(h) .. ":" .. tostring(sub) .. ":" .. tostring(created) .. ":" .. tostring(exists) .. ":" .. tostring(setOk) .. ":" .. tostring(val))
    ui.off(sub)
    ui.emit("evt")
end
)lua",
                                   "ui_absent.lua"),
          "load ui absent script");
    bool sawUiAbsent = false;
    for (const auto &entry : logs) {
        if (entry == "ui:0:0:false:false:false:nil") {
            sawUiAbsent = true;
        }
    }
    check(sawUiAbsent, "lua ui module safely no-ops without a UiContext");
    scripts.clearScene();

    // lua audio module must gracefully handle an unset AudioEngine
    logs.clear();
    check(scripts.loadScriptString(tpRuntime,
                                   tpHandle,
                                   R"lua(
function onReady()
    local s = audio.playSound("sfx/jump.wav")
    local m = audio.playMusic("music/theme.ogg")
    local p = audio.isMusicPlaying()
    local b = audio.addBus("SFX")
    local names = audio.getBusNames()
    local db = audio.getBusVolumeDb("Master")
    local lin = audio.dbToLinear(-80)
    local back = audio.linearToDb(0)
    log("audio_absent:" .. tostring(s) .. ":" .. tostring(m) .. ":" .. tostring(p) .. ":" .. tostring(b) .. ":" .. tostring(#names) .. ":" .. tostring(db) .. ":" .. tostring(lin) .. ":" .. tostring(back))
    audio.stopAllSources()
    audio.stopMusic()
    audio.pauseMusic()
    audio.resumeMusic()
    audio.setBusVolumeDb("Master", -6)
    audio.setBusMuted("Master", true)
    audio.setBusSolo("Master", true)
end
)lua",
                                   "audio_absent.lua"),
          "load audio absent script");
    bool sawAudioAbsent = false;
    for (const auto &entry : logs) {
        if (entry == "audio_absent:false:false:false:false:0:0.0:0.0:-80.0") {
            sawAudioAbsent = true;
        }
    }
    check(sawAudioAbsent, "lua audio module safely no-ops without an AudioEngine");
    scripts.clearScene();

    // lua audio module bus controls work even without an initialized audio device
    {
        kaira::runtime::AudioEngine audioEngine;
        scripts.setAudioEngine(&audioEngine);
        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
function onReady()
    local a1 = audio.addBus("Music")
    local a2 = audio.addBus("SFX")
    local dup = audio.addBus("SFX")
    local s1 = audio.setBusSend("SFX", "Music")
    local parent = audio.getBusSend("SFX")
    local cyc = audio.setBusSend("Music", "SFX")
    audio.setBusVolumeDb("SFX", -6.0)
    local db = audio.getBusVolumeDb("SFX")
    audio.setBusMuted("SFX", true)
    local muted = audio.isBusMuted("SFX")
    audio.setBusSolo("Music", true)
    local solo = audio.isBusSolo("Music")
    local names = audio.getBusNames()
    local removed = audio.removeBus("SFX")
    local stillHas = audio.hasBus("SFX")
    local playOk = audio.playSound("sfx/nope.wav")
    local musicOk = audio.playMusic("music/nope.ogg")
    local half = audio.linearToDb(0.5)
    local unity = audio.dbToLinear(0.0)
    log("audio_bus:" .. tostring(a1) .. ":" .. tostring(a2) .. ":" .. tostring(dup) .. ":" .. tostring(s1) .. ":" .. parent .. ":" .. tostring(cyc) .. ":" .. tostring(db) .. ":" .. tostring(muted) .. ":" .. tostring(solo) .. ":" .. tostring(#names) .. ":" .. tostring(removed) .. ":" .. tostring(stillHas) .. ":" .. tostring(playOk) .. ":" .. tostring(musicOk))
    log("audio_conv:" .. string.format("%.2f:%.2f", half, unity))
end
)lua",
                                       "audio_bus.lua"),
              "load audio bus script");
        bool sawBus = false;
        bool sawConv = false;
        for (const auto &entry : logs) {
            if (entry == "audio_bus:true:true:false:true:Music:false:-6.0:true:true:3:true:false:false:false") {
                sawBus = true;
            }
            if (entry == "audio_conv:-6.02:1.00") {
                sawConv = true;
            }
        }
        check(sawBus, "lua audio module manages buses, routing, volume, mute, and solo");
        check(sawConv, "lua audio conversion helpers compute linear/dB accurately");
        scripts.clearScene();
        scripts.setAudioEngine(nullptr);
    }

    // scene.spawn / scene.destroy / entity:destroy / entity:isValid / entity:getParent
    {
        namespace fs = std::filesystem;
        const fs::path tempDir = fs::temp_directory_path() / "kaira_test_lua_spawn";
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        fs::create_directories(tempDir, ec);

        {
            std::ofstream out(tempDir / "spawned.lua");
            out << R"lua(
exports({
    tag = "default",
})
function onReady()
    log("spawn_ready:" .. entity:getName() .. ":" .. tostring(props.tag))
end
function onDestroy()
    log("spawn_destroy:" .. entity:getName())
end
)lua";
        }

        kaira::shared::Scene prefab;
        auto &root = prefab.createEntity("Bullet");
        kaira::shared::ScriptComponent sc;
        sc.scriptPath = "spawned.lua";
        sc.properties.push_back({"tag", std::string("player_shot")});
        root.setComponent(sc);
        kaira::shared::RigidBody2DComponent rb;
        rb.mass = 1.0f;
        root.setComponent(rb);
        kaira::shared::Collider2DComponent col;
        col.shape = kaira::shared::Collider2DShape::Circle;
        col.radius = 0.25f;
        root.setComponent(col);
        auto &child = prefab.createEntity("Trail", root.id);
        child.transform.position = {-1.0f, 0.0f};
        check(kaira::shared::saveScene(prefab, (tempDir / "bullet.kscene").string()).ok, "save bullet prefab");

        kaira::shared::Scene hostShared;
        auto &spawner = hostShared.createEntity("Spawner");
        const auto spawnerId = spawner.id;
        kaira::runtime::RuntimeScene spawnScene;
        check(spawnScene.instantiate(hostShared), "instantiate host scene for spawn test");
        const entt::entity spawnerEntity = spawnScene.findEntity(spawnerId);

        kaira::runtime::PhysicsWorld2D spawnPhysics;
        check(spawnPhysics.init({0.0f, 0.0f}), "init spawn physics");
        kaira::runtime::SignalDispatcher spawnSignals;
        scripts.setPhysics(&spawnPhysics);
        scripts.setSignalDispatcher(&spawnSignals);
        scripts.setBasePath(tempDir.string());
        logs.clear();
        errors.clear();

        check(scripts.loadScriptString(spawnScene,
                                       spawnerEntity,
                                       R"lua(
spawned = nil
destroyedDuringUpdate = false
function onReady()
    local bad = scene.spawn("missing.kscene")
    log("bad_nil:" .. tostring(bad == nil))
    spawned = scene.spawn("bullet.kscene", 7.0, 3.0, 0.5, entity)
    if spawned then
        local x, y = spawned:getPosition()
        local parent = spawned:getParent()
        log("spawn_pos:" .. string.format("%.1f:%.1f:%.1f:%s", x, y, spawned:getRotation(), parent and parent:getName() or "none"))
        log("valid_before:" .. tostring(spawned:isValid()))
        spawned:connect("ping", function() log("ping_fired") end)
    end
end
function onUpdate(dt)
    if spawned and not destroyedDuringUpdate then
        destroyedDuringUpdate = true
        local ok = spawned:destroy()
        log("destroy_queued:" .. tostring(ok) .. ":" .. tostring(spawned:isValid()))
    end
end
)lua",
                                       "spawner.lua"),
              "load spawner script");

        bool sawBadNil = false;
        bool sawReady = false;
        bool sawPos = false;
        bool sawValidBefore = false;
        for (const auto &entry : logs) {
            if (entry == "bad_nil:true") {
                sawBadNil = true;
            } else if (entry == "spawn_ready:Bullet:player_shot") {
                sawReady = true;
            } else if (entry == "spawn_pos:7.0:3.0:0.5:Spawner") {
                sawPos = true;
            } else if (entry == "valid_before:true") {
                sawValidBefore = true;
            }
        }
        check(sawBadNil, "scene.spawn returns nil for missing prefab");
        check(!errors.empty(), "scene.spawn logs error for missing prefab");
        check(sawReady, "spawned prefab script runs onReady with props override");
        check(sawPos, "scene.spawn applies position, rotation, and parent");
        check(sawValidBefore, "spawned entity reports valid before destroy");
        check(spawnScene.registry().storage<entt::entity>().free_list() == 3, "spawned root + child exist alongside spawner");

        // find the spawned bullet entity id to verify physics body creation & removal
        kaira::shared::EntityId bulletId = kaira::shared::kInvalidEntityId;
        const auto nameView = spawnScene.registry().view<kaira::runtime::IdComponent, kaira::runtime::NameComponent>();
        for (const entt::entity e : nameView) {
            if (nameView.get<kaira::runtime::NameComponent>(e).name == "Bullet") {
                bulletId = nameView.get<kaira::runtime::IdComponent>(e).id;
                break;
            }
        }
        check(bulletId != kaira::shared::kInvalidEntityId && spawnPhysics.hasBody(bulletId), "spawned prefab created physics body");

        scripts.update(0.016);

        bool sawQueued = false;
        bool sawDestroy = false;
        for (const auto &entry : logs) {
            if (entry == "destroy_queued:true:false") {
                sawQueued = true;
            } else if (entry == "spawn_destroy:Bullet") {
                sawDestroy = true;
            }
        }
        check(sawQueued, "entity:destroy queues teardown and immediately marks entity invalid");
        check(sawDestroy, "deferred destroy invokes onDestroy at end of update");
        check(spawnScene.findEntity(bulletId) == entt::null, "destroyed prefab root removed from scene");
        check(spawnScene.registry().storage<entt::entity>().free_list() == 1, "destroyed prefab subtree removes children");
        check(!spawnPhysics.hasBody(bulletId), "destroyed prefab physics body removed");
        check(spawnSignals.connectionCount() == 0, "destroyed prefab signals disconnected");

        scripts.clearScene();
        scripts.setSignalDispatcher(nullptr);
        scripts.setPhysics(nullptr);
        scripts.setBasePath({});
        spawnPhysics.shutdown();
        fs::remove_all(tempDir, ec);
    }

    // scene.change / scene.reload / scene.getCurrentPath
    {
        namespace fs = std::filesystem;
        const fs::path tempDir = fs::temp_directory_path() / "kaira_test_scene_switch";
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        fs::create_directories(tempDir, ec);

        auto writeText = [](const fs::path &path, const std::string &content) {
            std::ofstream out(path);
            out << content;
        };

        writeText(tempDir / "scene_a.lua", R"lua(
function onReady()
    log("a_ready:" .. tostring(scene.getCurrentPath()))
end

function onUpdate(dt)
    local missing = scene.change("does_not_exist.kscene")
    log("a_missing:" .. tostring(missing))
    -- last write wins: reload is superseded by change to scene_b with stopMusic=false
    local r1 = scene.reload(true)
    local r2 = scene.change("scene_b.kscene", false)
    log("a_queued:" .. tostring(r1) .. ":" .. tostring(r2))
    -- current scene is still active until end of tick
    log("a_still_here:" .. tostring(scene.findEntityByName("NodeA") ~= nil))
end

function onDestroy()
    log("a_destroy")
end
)lua");

        writeText(tempDir / "scene_b.lua", R"lua(
function onReady()
    log("b_ready:" .. tostring(scene.findEntityByName("NodeB") ~= nil))
end

function onUpdate(dt)
    local ok = scene.reload(false)
    log("b_reload:" .. tostring(ok))
end
)lua");

        writeText(tempDir / "loop.lua", R"lua(
function onReady()
    log("loop_ready")
    scene.reload()
end
)lua");

        const fs::path sceneAPath = tempDir / "scene_a.kscene";
        const fs::path sceneBPath = tempDir / "scene_b.kscene";
        const fs::path loopPath = tempDir / "loop.kscene";

        kaira::shared::Scene sceneAData;
        sceneAData.name = "SceneA";
        kaira::shared::Entity nodeA;
        nodeA.id = 1;
        nodeA.name = "NodeA";
        kaira::shared::ScriptComponent scriptA;
        scriptA.scriptPath = "scene_a.lua";
        nodeA.components.push_back(scriptA);
        sceneAData.entities.push_back(nodeA);
        check(kaira::shared::saveScene(sceneAData, sceneAPath.string()).ok, "save scene_a.kscene");

        kaira::shared::Scene sceneBData;
        sceneBData.name = "SceneB";
        kaira::shared::Entity nodeB;
        nodeB.id = 1;
        nodeB.name = "NodeB";
        kaira::shared::ScriptComponent scriptB;
        scriptB.scriptPath = "scene_b.lua";
        nodeB.components.push_back(scriptB);
        sceneBData.entities.push_back(nodeB);
        check(kaira::shared::saveScene(sceneBData, sceneBPath.string()).ok, "save scene_b.kscene");

        kaira::shared::Scene loopData;
        loopData.name = "Loop";
        kaira::shared::Entity loopNode;
        loopNode.id = 1;
        loopNode.name = "LoopNode";
        kaira::shared::ScriptComponent loopScript;
        loopScript.scriptPath = "loop.lua";
        loopNode.components.push_back(loopScript);
        loopData.entities.push_back(loopNode);
        check(kaira::shared::saveScene(loopData, loopPath.string()).ok, "save loop.kscene");

        logs.clear();
        errors.clear();
        scripts.setBasePath(tempDir.string());
        scripts.setSceneChangeHandler({});

        // in-memory scene has no sourcePath so scene.reload() must return false and getCurrentPath() is nil
        kaira::runtime::RuntimeScene memScene;
        check(memScene.instantiate(sceneAData), "instantiate in-memory scene");
        scripts.bindScene(memScene);
        check(scripts.loadScriptString(memScene,
                                       memScene.findEntity(1),
                                       R"lua(
log("mem_path:" .. tostring(scene.getCurrentPath()))
log("mem_reload:" .. tostring(scene.reload()))
)lua",
                                       "mem_test.lua"),
              "run in-memory scene path/reload check");
        bool sawMemPathNil = false;
        bool sawMemReloadFalse = false;
        for (const auto &entry : logs) {
            if (entry == "mem_path:nil") {
                sawMemPathNil = true;
            } else if (entry == "mem_reload:false") {
                sawMemReloadFalse = true;
            }
        }
        check(sawMemPathNil, "scene.getCurrentPath returns nil for in-memory scenes");
        check(sawMemReloadFalse, "scene.reload returns false for in-memory scenes");

        // custom handler verifies deferred switch, last-write-wins, and stopMusic forwarding
        logs.clear();
        errors.clear();
        kaira::runtime::RuntimeScene activeScene;
        check(activeScene.loadFromFile(sceneAPath.string()), "load scene_a.kscene");
        check(activeScene.sourcePath() == sceneAPath.string(), "RuntimeScene tracks sourcePath");

        std::string capturedPath;
        bool capturedStopMusic = true;
        int handlerCalls = 0;
        scripts.setSceneChangeHandler([&](const std::string &resolvedPath, bool stopMusic, std::string *outError) {
            ++handlerCalls;
            capturedPath = resolvedPath;
            capturedStopMusic = stopMusic;
            if (!activeScene.loadFromFile(resolvedPath, outError)) {
                return false;
            }
            scripts.clearScene();
            scripts.bindScene(activeScene);
            return true;
        });

        scripts.bindScene(activeScene);
        check(handlerCalls == 0, "no scene change queued on bind");
        scripts.update(0.016);

        bool sawMissingFalse = false;
        bool sawQueuedTrue = false;
        bool sawStillHere = false;
        bool sawADestroy = false;
        bool sawBReady = false;
        for (const auto &entry : logs) {
            if (entry == "a_missing:false") {
                sawMissingFalse = true;
            } else if (entry == "a_queued:true:true") {
                sawQueuedTrue = true;
            } else if (entry == "a_still_here:true") {
                sawStillHere = true;
            } else if (entry == "a_destroy") {
                sawADestroy = true;
            } else if (entry == "b_ready:true") {
                sawBReady = true;
            }
        }
        check(sawMissingFalse, "scene.change returns false for missing file");
        check(sawQueuedTrue, "scene.reload and scene.change return true for existing file");
        check(sawStillHere, "scene.change defers teardown until end of tick");
        check(sawADestroy, "previous scene runs onDestroy on deferred switch");
        check(sawBReady, "target scene loads and runs onReady");
        check(handlerCalls == 1, "last-write-wins coalesces multiple scene change calls per tick");
        check(fs::path(capturedPath).lexically_normal() == sceneBPath.lexically_normal(), "handler receives resolved target scene path");
        check(!capturedStopMusic, "scene.change forwards stopMusic=false to handler");

        // reload scene_b with stopMusic=false
        handlerCalls = 0;
        capturedStopMusic = true;
        scripts.update(0.016);
        check(handlerCalls == 1, "scene.reload triggers handler on flush");
        check(fs::path(capturedPath).lexically_normal() == sceneBPath.lexically_normal(), "scene.reload targets current sourcePath");
        check(!capturedStopMusic, "scene.reload forwards stopMusic=false to handler");

        // fallback path without custom handler still guards against unconditional onReady reload loops
        logs.clear();
        errors.clear();
        scripts.setSceneChangeHandler({});
        kaira::runtime::RuntimeScene loopScene;
        check(loopScene.loadFromFile(loopPath.string()), "load loop.kscene");
        scripts.bindScene(loopScene);
        bool sawRecursionError = false;
        for (const auto &err : errors) {
            if (err.find("recursion limit") != std::string::npos) {
                sawRecursionError = true;
            }
        }
        check(sawRecursionError, "onReady reload loop stops at recursion depth guard");

        scripts.clearScene();
        scripts.setSceneChangeHandler({});
        scripts.setBasePath({});
        fs::remove_all(tempDir, ec);
    }

    // mouse, scroll, and gamepad input bindings
    {
        scripts.setInput(nullptr);
        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
function onReady()
    local mx, my = input.getMousePosition()
    local dx, dy = input.getMouseDelta()
    local sx, sy = input.getScrollDelta()
    log("null_pos:" .. mx .. "," .. my)
    log("null_delta:" .. dx .. "," .. dy)
    log("null_scroll:" .. sx .. "," .. sy)
    log("null_btn:" .. tostring(input.isMouseButtonDown(MouseButton.Left)))
    log("null_pad_count:" .. tostring(input.getGamepadCount()))
    log("null_pad_conn:" .. tostring(input.isGamepadConnected(0)))
    log("null_pad_axis:" .. tostring(input.getGamepadAxis(0, GamepadAxis.LeftX)))
end
)lua",
                                       "input_null.lua"),
              "load null input script");

        auto hasLog = [&logs](const std::string &expected) {
            for (const auto &entry : logs) {
                if (entry == expected) {
                    return true;
                }
            }
            return false;
        };
        check(hasLog("null_pos:0.0,0.0") || hasLog("null_pos:0,0"), "null input mousePosition returns 0,0");
        check(hasLog("null_delta:0.0,0.0") || hasLog("null_delta:0,0"), "null input mouseDelta returns 0,0");
        check(hasLog("null_scroll:0.0,0.0") || hasLog("null_scroll:0,0"), "null input scrollDelta returns 0,0");
        check(hasLog("null_btn:false"), "null input mouse button returns false");
        check(hasLog("null_pad_count:0"), "null input gamepadCount returns 0");
        check(hasLog("null_pad_conn:false"), "null input isGamepadConnected returns false");
        check(hasLog("null_pad_axis:0.0") || hasLog("null_pad_axis:0"), "null input gamepadAxis returns 0");

        kaira::runtime::InputState state;
        state.addMouseMotion(120.5f, 64.25f, 3.0f, -2.0f);
        state.setMouseButtonState(SDL_BUTTON_LEFT, true, 120.5f, 64.25f);
        state.addScroll(0.5f, -1.5f);

        kaira::runtime::GamepadState pad;
        pad.id = 1;
        kaira::runtime::InputState::updateButtonState(pad.buttonsDown,
                                                      pad.buttonsPressed,
                                                      pad.buttonsReleased,
                                                      static_cast<std::size_t>(SDL_GAMEPAD_BUTTON_SOUTH),
                                                      true);
        pad.axes[SDL_GAMEPAD_AXIS_LEFTX] = 0.75f;
        pad.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 0.5f;
        state.gamepads.push_back(pad);

        kaira::runtime::Input input(&state);
        scripts.setInput(&input);
        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
local function logState(prefix)
    local mx, my = input.getMousePosition()
    local dx, dy = input.getMouseDelta()
    local sx, sy = input.getScrollDelta()
    log(prefix .. "_pos:" .. mx .. "," .. my)
    log(prefix .. "_delta:" .. dx .. "," .. dy)
    log(prefix .. "_scroll:" .. sx .. "," .. sy)
    log(prefix .. "_mb:" .. tostring(input.isMouseButtonDown(MouseButton.Left)) .. ","
        .. tostring(input.isMouseButtonPressed(MouseButton.Left)) .. ","
        .. tostring(input.isMouseButtonReleased(MouseButton.Left)))
    log(prefix .. "_pad:" .. tostring(input.getGamepadCount()) .. ","
        .. tostring(input.isGamepadConnected(0)) .. ","
        .. tostring(input.isGamepadConnected(1)) .. ","
        .. tostring(input.isGamepadConnected(-1)))
    log(prefix .. "_gb:" .. tostring(input.isGamepadButtonDown(0, GamepadButton.South)) .. ","
        .. tostring(input.isGamepadButtonPressed(0, GamepadButton.South)) .. ","
        .. tostring(input.isGamepadButtonReleased(0, GamepadButton.South)))
    log(prefix .. "_ga:" .. tostring(input.getGamepadAxis(0, GamepadAxis.LeftX)) .. ","
        .. tostring(input.getGamepadAxis(0, GamepadAxis.RightTrigger)) .. ","
        .. tostring(input.getGamepadAxis(1, GamepadAxis.LeftX)) .. ","
        .. tostring(input.getGamepadAxis(-1, GamepadAxis.LeftX)))
end

function onReady()
    logState("f1")
end

function onUpdate(dt)
    logState("f2")
end
)lua",
                                       "input_state.lua"),
              "load input state script");

        check(hasLog("f1_pos:120.5,64.25"), "frame 1 mouse position");
        check(hasLog("f1_delta:3.0,-2.0") || hasLog("f1_delta:3,-2"), "frame 1 mouse delta");
        check(hasLog("f1_scroll:0.5,-1.5"), "frame 1 scroll delta");
        check(hasLog("f1_mb:true,true,false"), "frame 1 mouse button down/pressed/released");
        check(hasLog("f1_pad:1,true,false,false"), "frame 1 gamepad count and connection checks");
        check(hasLog("f1_gb:true,true,false"), "frame 1 gamepad button down/pressed/released");
        check(hasLog("f1_ga:0.75,0.5,0.0,0.0") || hasLog("f1_ga:0.75,0.5,0,0"), "frame 1 gamepad axes and bounds");

        // advance to frame 2 and release mouse button and gamepad button
        state.beginFrame();
        state.setMouseButtonState(SDL_BUTTON_LEFT, false, 120.5f, 64.25f);
        kaira::runtime::InputState::updateButtonState(state.gamepads[0].buttonsDown,
                                                      state.gamepads[0].buttonsPressed,
                                                      state.gamepads[0].buttonsReleased,
                                                      static_cast<std::size_t>(SDL_GAMEPAD_BUTTON_SOUTH),
                                                      false);
        logs.clear();
        scripts.update(0.016);
        check(hasLog("f2_delta:0.0,0.0") || hasLog("f2_delta:0,0"), "frame 2 mouse delta cleared");
        check(hasLog("f2_scroll:0.0,0.0") || hasLog("f2_scroll:0,0"), "frame 2 scroll delta cleared");
        check(hasLog("f2_mb:false,false,true"), "frame 2 mouse button released transition");
        check(hasLog("f2_gb:false,false,true"), "frame 2 gamepad button released transition");

        // getMouseWorldPosition without camera provider returns 0,0
        scripts.setCameraProvider({});
        state.addMouseMotion(640.0f, 360.0f, 0.0f, 0.0f);
        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
function onReady()
    local wx, wy = input.getMouseWorldPosition()
    log("world:" .. wx .. "," .. wy)
end
)lua",
                                       "mouse_world_null.lua"),
              "load mouse_world_null.lua");
        check(hasLog("world:0.0,0.0") || hasLog("world:0,0"), "getMouseWorldPosition returns 0,0 without camera provider");

        // getMouseWorldPosition with active camera provider
        kaira::shared::Camera2D cam;
        cam.position = {10.0f, -5.0f};
        cam.zoom = 2.0f;
        cam.setViewportSize(1280.0f, 720.0f);
        scripts.setCameraProvider([&cam]() {
            return cam;
        });

        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
function onReady()
    local wx, wy = input.getMouseWorldPosition()
    log("world:" .. wx .. "," .. wy)
end
)lua",
                                       "mouse_world_center.lua"),
              "load mouse_world_center.lua");
        check(hasLog("world:10.0,-5.0") || hasLog("world:10,-5"), "screen center maps to camera position");

        state.addMouseMotion(1280.0f, 0.0f, 0.0f, 0.0f);
        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
function onReady()
    local wx, wy = input.getMouseWorldPosition()
    log("world:" .. wx .. "," .. wy)
end
)lua",
                                       "mouse_world_corner.lua"),
              "load mouse_world_corner.lua");
        check(hasLog("world:330.0,175.0") || hasLog("world:330,175"), "screen top-right maps with y-up and zoom");

        scripts.clearScene();
        scripts.setCameraProvider({});
        scripts.setInput(nullptr);
    }

    // full Key constant table and text input bindings
    {
        kaira::runtime::InputState keyState;
        kaira::runtime::Input keyInput(&keyState);
        keyState.setKeyState(SDL_SCANCODE_Z, true, false);
        keyState.setKeyState(SDL_SCANCODE_5, true, false);
        keyState.setKeyState(SDL_SCANCODE_TAB, true, false);
        keyState.setKeyState(SDL_SCANCODE_LCTRL, true, false);
        keyState.setKeyState(SDL_SCANCODE_F12, true, false);
        keyState.appendTextInput("A");
        scripts.setInput(&keyInput);

        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
function onReady()
    local expectedKeys = {
        "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
        "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
        "Num0", "Num1", "Num2", "Num3", "Num4", "Num5", "Num6", "Num7", "Num8", "Num9",
        "Escape", "Enter", "Space", "Tab", "Backspace", "Delete",
        "Up", "Down", "Left", "Right",
        "LShift", "RShift", "LCtrl", "RCtrl", "LAlt", "RAlt",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    }
    local missing = 0
    for i, name in ipairs(expectedKeys) do
        if Key[name] ~= i then
            log("badkey:" .. name .. "=" .. tostring(Key[name]))
            missing = missing + 1
        end
    end
    local count = 0
    for _ in pairs(Key) do
        count = count + 1
    end
    log("keys:" .. count .. ":" .. missing)
    log("down:" .. tostring(input.isKeyDown(Key.Z))
        .. "," .. tostring(input.isKeyDown(Key.Num5))
        .. "," .. tostring(input.isKeyDown(Key.Tab))
        .. "," .. tostring(input.isKeyDown(Key.LCtrl))
        .. "," .. tostring(input.isKeyDown(Key.F12)))
    log("pressed:" .. tostring(input.isKeyPressed(Key.Z))
        .. "," .. tostring(input.isKeyPressed(Key.F12))
        .. "," .. tostring(input.isKeyPressed(Key.A)))
    log("released_init:" .. tostring(input.isKeyReleased(Key.Z)))
    log("text:" .. input.getTextInput())
    log("char_default:" .. tostring(input.isCharPressed("a"))
        .. "," .. tostring(input.isCharPressed("A"))
        .. "," .. tostring(input.isCharPressed("a", false)))
    log("char_sens:" .. tostring(input.isCharPressed("a", true))
        .. "," .. tostring(input.isCharPressed("A", true))
        .. "," .. tostring(input.isCharPressed("")))
end

function onUpdate()
    log("released:" .. tostring(input.isKeyReleased(Key.Z))
        .. "," .. tostring(input.isKeyReleased(Key.F12)))
end
)lua",
                                       "full_key_table.lua"),
              "load full_key_table.lua");
        auto hasLog = [&logs](const std::string &expected) {
            for (const auto &entry : logs) {
                if (entry == expected) {
                    return true;
                }
            }
            return false;
        };
        check(hasLog("keys:64:0"), "Lua Key table binds all 64 KeyCode values matching enum order");
        check(hasLog("down:true,true,true,true,true"), "isKeyDown works for newly bound letter, digit, control, modifier, and function keys");
        check(hasLog("pressed:true,true,false"), "isKeyPressed works for newly bound keys");
        check(hasLog("released_init:false"), "isKeyReleased is false on press frame");
        check(hasLog("text:A"), "getTextInput returns exact frame text");
        check(hasLog("char_default:true,true,true"), "isCharPressed defaults to case-insensitive");
        check(hasLog("char_sens:false,true,false"), "isCharPressed supports opt-in case sensitivity and empty string");

        keyState.beginFrame();
        keyState.setKeyState(SDL_SCANCODE_Z, false, false);
        scripts.update(0.016);
        check(hasLog("released:true,false"), "isKeyReleased returns true only on release frame");

        scripts.clearScene();
        scripts.setInput(nullptr);
    }

    // custom sprite shader bindings on Entity
    {
        kaira::shared::Scene shaderScene;
        shaderScene.name = "ShaderBindings";
        auto &spriteEntity = shaderScene.createEntity("SpriteNode");
        spriteEntity.setComponent(kaira::shared::SpriteComponent{});
        const auto spriteId = spriteEntity.id;
        auto &plainEntity = shaderScene.createEntity("PlainNode");
        const auto plainId = plainEntity.id;

        kaira::runtime::RuntimeScene runtimeShaderScene;
        check(runtimeShaderScene.instantiate(shaderScene), "instantiate shader test scene");
        const entt::entity spriteHandle = runtimeShaderScene.findEntity(spriteId);
        const entt::entity plainHandle = runtimeShaderScene.findEntity(plainId);

        logs.clear();
        scripts.bindScene(runtimeShaderScene);
        check(scripts.loadScriptString(runtimeShaderScene,
                                       spriteHandle,
                                       R"lua(
function onReady()
    log("initial:" .. tostring(entity:getShader()))
    log("set:" .. tostring(entity:setShader("shaders/pulse.spv")))
    log("after:" .. tostring(entity:getShader()))

    log("p_miss:" .. tostring(entity:getShaderParam("missing")))
    log("p_f:" .. tostring(entity:setShaderParam("intensity", 1.5)))
    log("p_f_upd:" .. tostring(entity:setShaderParam("intensity", 2.25)))
    log("p_f_get:" .. tostring(entity:getShaderParam("intensity")))

    log("p_v2:" .. tostring(entity:setShaderParam("offset", 0.25, -0.5)))
    local ox, oy = entity:getShaderParam("offset")
    log("p_v2_get:" .. tostring(ox) .. "," .. tostring(oy))

    log("p_v4:" .. tostring(entity:setShaderParam("tint", 1.0, 0.5, 0.25, 0.75)))
    local r, g, b, a = entity:getShaderParam("tint")
    log("p_v4_get:" .. tostring(r) .. "," .. tostring(g) .. "," .. tostring(b) .. "," .. tostring(a))

    local okBad = pcall(function() entity:setShaderParam("bad", 1, 2, 3) end)
    log("p_bad:" .. tostring(okBad))
    local okEmpty = pcall(function() entity:setShaderParam("bad") end)
    log("p_empty:" .. tostring(okEmpty))

    entity:clearShaderParams()
    log("p_cleared:" .. tostring(entity:getShaderParam("intensity")))

    entity:setShader(nil)
    log("cleared_nil:" .. tostring(entity:getShader()))
    entity:setShader("shaders/other.spv")
    entity:setShader("")
    log("cleared_empty:" .. tostring(entity:getShader()))

    log("atlas_init:" .. tostring(entity:getAtlasRegion()))
    log("atlas_set:" .. tostring(entity:setAtlasRegion(8, 16, 32, 48)))
    local ax, ay, aw, ah = entity:getAtlasRegion()
    log("atlas_get:" .. tostring(ax) .. "," .. tostring(ay) .. "," .. tostring(aw) .. "," .. tostring(ah))
    entity:clearAtlasRegion()
    log("atlas_cleared:" .. tostring(entity:getAtlasRegion()))
end
)lua",
                                       "sprite_shader.lua"),
              "load sprite shader script");

        check(scripts.loadScriptString(runtimeShaderScene,
                                       plainHandle,
                                       R"lua(
function onReady()
    log("plain_get:" .. tostring(entity:getShader()))
    log("plain_set:" .. tostring(entity:setShader("shaders/pulse.spv")))
    log("plain_pset:" .. tostring(entity:setShaderParam("x", 1.0)))
    log("plain_pget:" .. tostring(entity:getShaderParam("x")))
    entity:clearShaderParams()
    log("plain_atlas_get:" .. tostring(entity:getAtlasRegion()))
    log("plain_atlas_set:" .. tostring(entity:setAtlasRegion(0, 0, 16, 16)))
end
)lua",
                                       "plain_shader.lua"),
              "load plain entity shader script");

        auto hasLog = [&logs](const std::string &expected) {
            return std::find(logs.begin(), logs.end(), expected) != logs.end();
        };

        check(hasLog("initial:nil"), "entity:getShader returns nil initially");
        check(hasLog("set:true"), "entity:setShader returns true on sprite");
        check(hasLog("after:shaders/pulse.spv"), "entity:getShader returns updated shader path");
        check(hasLog("p_miss:nil"), "entity:getShaderParam returns nil for unknown parameter");
        check(hasLog("p_f:true"), "entity:setShaderParam accepts float");
        check(hasLog("p_f_upd:true"), "entity:setShaderParam updates existing float");
        check(hasLog("p_f_get:2.25"), "entity:getShaderParam returns updated float");
        check(hasLog("p_v2:true"), "entity:setShaderParam accepts vec2");
        check(hasLog("p_v2_get:0.25,-0.5"), "entity:getShaderParam returns unpacked vec2");
        check(hasLog("p_v4:true"), "entity:setShaderParam accepts vec4");
        check(hasLog("p_v4_get:1.0,0.5,0.25,0.75"), "entity:getShaderParam returns unpacked vec4");
        check(hasLog("p_bad:false"), "entity:setShaderParam rejects 3 numeric arguments");
        check(hasLog("p_empty:false"), "entity:setShaderParam rejects 0 numeric arguments");
        check(hasLog("p_cleared:nil"), "entity:clearShaderParams removes all parameters");
        check(hasLog("cleared_nil:nil"), "entity:setShader(nil) clears shaderPath");
        check(hasLog("cleared_empty:nil"), "entity:setShader(\"\") clears shaderPath");

        check(hasLog("plain_get:nil"), "entity:getShader returns nil without sprite");
        check(hasLog("plain_set:false"), "entity:setShader returns false without sprite");
        check(hasLog("plain_pset:false"), "entity:setShaderParam returns false without sprite");
        check(hasLog("plain_pget:nil"), "entity:getShaderParam returns nil without sprite");
        check(hasLog("atlas_init:nil"), "entity:getAtlasRegion returns nil initially");
        check(hasLog("atlas_set:true"), "entity:setAtlasRegion returns true on sprite");
        check(hasLog("atlas_get:8.0,16.0,32.0,48.0"), "entity:getAtlasRegion returns pixel rect");
        check(hasLog("atlas_cleared:nil"), "entity:clearAtlasRegion disables atlas mode");
        check(hasLog("plain_atlas_get:nil"), "entity:getAtlasRegion returns nil without sprite");
        check(hasLog("plain_atlas_set:false"), "entity:setAtlasRegion returns false without sprite");

        const auto *sprite = runtimeShaderScene.registry().try_get<kaira::runtime::SpriteComponent>(spriteHandle);
        check(sprite != nullptr && sprite->shaderPath.empty() && sprite->shaderParams.empty(), "cleared shader path and params reflected on SpriteComponent");

        scripts.clearScene();
    }

    // particle emitter Lua Entity methods
    {
        kaira::shared::Scene particleScene;
        auto &emitterEntity = particleScene.createEntity("Emitter");
        kaira::shared::ParticleEmitter2DComponent em;
        em.emitting = false;
        em.oneShot = false;
        em.maxParticles = 10;
        em.burstCount = 3;
        emitterEntity.setComponent(em);

        kaira::runtime::RuntimeScene runtimeParticleScene;
        runtimeParticleScene.instantiate(particleScene);
        const entt::entity emitterHandle = runtimeParticleScene.findEntity(emitterEntity.id);
        logs.clear();

        check(scripts.loadScriptString(runtimeParticleScene,
                                       emitterHandle,
                                       R"lua(
function onReady()
    log("init_emit:" .. tostring(entity:isParticlesEmitting()))
    log("init_count:" .. tostring(entity:getParticleCount()))
    log("burst_default:" .. tostring(entity:emitBurst()))
    log("after_burst:" .. tostring(entity:getParticleCount()))
    log("burst_5:" .. tostring(entity:emitBurst(5)))
    log("start:" .. tostring(entity:startParticles()))
    log("emitting_now:" .. tostring(entity:isParticlesEmitting()))
    log("stop:" .. tostring(entity:stopParticles()))
    log("emitting_stopped:" .. tostring(entity:isParticlesEmitting()))
    log("clear:" .. tostring(entity:clearParticles()))
    log("after_clear:" .. tostring(entity:getParticleCount()))
    log("restart:" .. tostring(entity:restartParticles()))
    log("after_restart:" .. tostring(entity:getParticleCount()))
end
)lua",
                                       "particles.lua"),
              "load particle script");

        auto hasLog = [&logs](const std::string &expected) {
            return std::find(logs.begin(), logs.end(), expected) != logs.end();
        };
        check(hasLog("init_emit:false"), "isParticlesEmitting reflects initial false");
        check(hasLog("init_count:0"), "getParticleCount starts at 0");
        check(hasLog("burst_default:3"), "emitBurst() uses burstCount");
        check(hasLog("after_burst:3"), "getParticleCount updated after burst");
        check(hasLog("burst_5:5"), "emitBurst(5) spawns 5 particles");
        check(hasLog("start:true"), "startParticles succeeds");
        check(hasLog("emitting_now:true"), "isParticlesEmitting true after start");
        check(hasLog("stop:true"), "stopParticles succeeds");
        check(hasLog("emitting_stopped:false"), "isParticlesEmitting false after stop");
        check(hasLog("clear:true"), "clearParticles succeeds");
        check(hasLog("after_clear:0"), "getParticleCount is 0 after clear");
        check(hasLog("restart:true"), "restartParticles succeeds");
        check(hasLog("after_restart:3"), "restartParticles spawns burstCount");

        scripts.clearScene();
    }

    // scriptApiSymbols must have no duplicates and match the live Lua VM surface
    {
        const auto symbols = kaira::runtime::scriptApiSymbols();
        std::set<std::pair<std::string_view, std::string_view>> seen;
        for (const auto &sym : symbols) {
            const bool unique = seen.emplace(sym.scope, sym.name).second;
            check(unique, "scriptApiSymbols has no duplicate (scope, name) entries");
        }

        auto hasSymbol = [&seen](std::string_view scope, std::string_view name) {
            return seen.contains({scope, name});
        };

        kaira::runtime::TweenManager apiTweens;
        scripts.setTweenManager(&apiTweens);
        logs.clear();
        check(scripts.loadScriptString(tpRuntime,
                                       tpHandle,
                                       R"lua(
local function dumpTable(prefix, tbl)
    if type(tbl) ~= "table" then
        return
    end
    for k, _ in pairs(tbl) do
        if type(k) == "string" then
            log("api:" .. prefix .. ":" .. k)
        end
    end
end

function onReady()
    dumpTable("scene", scene)
    dumpTable("input", input)
    dumpTable("physics", physics)
    dumpTable("tween", tween)
    dumpTable("ui", ui)
    dumpTable("audio", audio)
    dumpTable("Ease", Ease)
    dumpTable("Key", Key)
    dumpTable("MouseButton", MouseButton)
    dumpTable("GamepadButton", GamepadButton)
    dumpTable("GamepadAxis", GamepadAxis)
    local entityMt = getmetatable(entity)
    dumpTable("Entity", entityMt and entityMt.__index or nil)
    local tw = tween.create()
    local twMt = tw and getmetatable(tw) or nil
    dumpTable("Tween", twMt and twMt.__index or nil)
    if tw then
        tw:kill()
    end
end
)lua",
                                       "api_parity.lua"),
              "load api parity script");

        int checkedCount = 0;
        for (const auto &entry : logs) {
            if (!entry.starts_with("api:")) {
                continue;
            }
            const auto secondColon = entry.find(':', 4);
            if (secondColon == std::string::npos) {
                continue;
            }
            const std::string_view scope(entry.data() + 4, secondColon - 4);
            const std::string_view name(entry.data() + secondColon + 1, entry.size() - secondColon - 1);
            ++checkedCount;
            if (!hasSymbol(scope, name)) {
                std::cerr << "FAIL: missing scriptApiSymbols entry for " << scope << "." << name << '\n';
                ++gFailures;
            }
        }
        check(checkedCount >= 100, "api parity script inspected all registered Lua API symbols");
        scripts.clearScene();
        scripts.setTweenManager(nullptr);
    }

    // 2D lighting Lua API bindings
    {
        kaira::shared::Scene authored;
        authored.name = "LightingLuaTest";
        auto &lamp = authored.createEntity("Lamp");
        lamp.setComponent(kaira::shared::PointLight2DComponent{});
        const auto lampId = lamp.id;
        auto &sun = authored.createEntity("Sun");
        sun.setComponent(kaira::shared::DirectionalLight2DComponent{});
        const auto sunId = sun.id;

        kaira::runtime::RuntimeScene scene;
        check(scene.instantiate(authored), "instantiate lighting Lua test scene");
        const entt::entity lampEntity = scene.findEntity(lampId);
        const entt::entity sunEntity = scene.findEntity(sunId);

        const std::size_t logsBefore = logs.size();
        const std::size_t errorsBefore = errors.size();
        scripts.bindScene(scene);
        check(scripts.loadScriptString(scene,
                                       lampEntity,
                                       R"lua(
function onReady()
    scene.setLightingEnabled(true)
    scene.setAmbientColor(0.2, 0.3, 0.4)
    scene.setAmbientIntensity(0.5)
    local ar, ag, ab = scene.getAmbientColor()
    local ai = scene.getAmbientIntensity()
    scene.setLightingQuality("performance")
    entity:setLightEnabled(false)
    entity:setLightColor(1.0, 0.5, 0.25)
    entity:setLightIntensity(2.5)
    entity:setLightRadius(9.0)
    entity:setLightCastShadows(true)
    if scene.isLightingEnabled()
        and scene.getLightingQuality() == "performance"
        and not entity:isLightEnabled()
        and math.abs(ar - 0.2) < 1e-4
        and math.abs(ag - 0.3) < 1e-4
        and math.abs(ab - 0.4) < 1e-4
        and math.abs(ai - 0.5) < 1e-4 then
        log("lighting_ok")
    end
end
)lua",
                                       "lighting.lua"),
              "load lighting Lua test script");

        bool sawLightingOk = false;
        for (std::size_t i = logsBefore; i < logs.size(); ++i) {
            if (logs[i] == "lighting_ok") {
                sawLightingOk = true;
                break;
            }
        }
        check(sawLightingOk, "Lua lighting script logged lighting_ok");

        check(scripts.loadScriptString(scene,
                                       sunEntity,
                                       R"lua(
function onReady()
    entity:setLightColor(0.8, 0.7, 0.6)
    entity:setLightIntensity(0.9)
    entity:setLightEnabled(false)
end
)lua",
                                       "dir_light.lua"),
              "load directional light Lua test script");

        const auto &dl = scene.registry().get<kaira::runtime::DirectionalLight2DComponent>(sunEntity);
        check(!dl.enabled, "Lua disabled directional light");
        check(approxEqual(dl.color.x, 0.8f) && approxEqual(dl.color.y, 0.7f) && approxEqual(dl.color.z, 0.6f), "Lua set directional light color");
        check(approxEqual(dl.intensity, 0.9f), "Lua set directional light intensity");

        check(scripts.loadScriptString(scene,
                                       lampEntity,
                                       R"lua(
function onReady()
    scene.setLightingQuality("invalid_preset")
end
)lua",
                                       "bad_lighting_quality.lua"),
              "load invalid lighting quality script");
        check(errors.size() > errorsBefore, "invalid lighting quality logged a Lua error");

        const auto &pl = scene.registry().get<kaira::runtime::PointLight2DComponent>(lampEntity);
        check(scene.lightingEnabled(), "Lua enabled scene lighting");
        check(scene.lightingQuality() == kaira::shared::LightingQuality::Performance, "Lua set lighting quality to performance");
        check(approxEqual(scene.ambientIntensity(), 0.5f), "Lua set ambient intensity");
        check(!pl.enabled, "Lua disabled point light");
        check(approxEqual(pl.color.x, 1.0f) && approxEqual(pl.color.y, 0.5f) && approxEqual(pl.color.z, 0.25f), "Lua set point light color");
        check(approxEqual(pl.intensity, 2.5f), "Lua set point light intensity");
        check(approxEqual(pl.radius, 9.0f), "Lua set point light radius");
        check(pl.castShadows, "Lua enabled point light shadows");
        scripts.clearScene();
    }

    // camera2d helper Lua bindings
    {
        kaira::shared::Scene authored;
        auto &camEntityData = authored.createEntity("Camera");
        kaira::shared::Camera2DComponent camComp;
        camComp.primary = true;
        camEntityData.setComponent(camComp);
        const kaira::shared::EntityId camId = camEntityData.id;
        auto &targetEntityData = authored.createEntity("Player");
        targetEntityData.transform.position = {40.0f, 20.0f};

        kaira::runtime::RuntimeScene scene;
        check(scene.instantiate(authored), "instantiate Lua camera test scene");
        const entt::entity camEntity = scene.findEntity(camId);

        check(scripts.loadScriptString(scene,
                                       camEntity,
                                       R"lua(
function onReady()
    local player = scene.findEntityByName("Player")
    assert(entity:setCameraFollowOffset(5, -5))
    assert(entity:setCameraSmoothing(true, 8))
    assert(entity:setCameraLimits(true, -100, 100, -80, 80))
    assert(entity:setCameraFollowTarget(player, true))
    assert(entity:snapCameraToTarget())
    assert(entity:addCameraTrauma(0.5))
    assert(entity:shakeCamera(10, 0.25, 0.03))
    assert(entity:stopCameraShake())
    assert(entity:setCameraFollowTarget(nil, false))
end
)lua",
                                       "camera_helpers.lua"),
              "load camera helpers Lua test script");

        const auto &cam = scene.registry().get<kaira::runtime::Camera2DComponent>(camEntity);
        check(cam.positionSmoothingEnabled && approxEqual(cam.positionSmoothingSpeed, 8.0f), "Lua configured camera smoothing");
        check(approxEqual(cam.followOffset.x, 5.0f) && approxEqual(cam.followOffset.y, -5.0f), "Lua set camera follow offset");
        check(cam.limitsEnabled && approxEqual(cam.limitLeft, -100.0f) && approxEqual(cam.limitTop, 80.0f), "Lua set camera limits");
        check(cam.followTarget == kaira::shared::kInvalidEntityId, "Lua cleared camera follow target");
        check(approxEqual(cam.trauma, 0.0f), "Lua stopped camera shake");
        scripts.clearScene();
    }

    // runtime entity creation and component add/remove/has (C++ and Lua)
    {
        namespace fs = std::filesystem;
        const fs::path tempDir = fs::temp_directory_path() / "kaira_test_dynamic_nodes";
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        fs::create_directories(tempDir, ec);
        {
            std::ofstream out(tempDir / "dyn.lua");
            out << R"lua(
function onReady()
    log("dyn_ready:" .. entity:getName())
end
function onDestroy()
    log("dyn_destroy:" .. entity:getName())
end
)lua";
        }

        kaira::runtime::RuntimeScene scene;
        kaira::runtime::PhysicsWorld2D physics;
        check(physics.init({0.0f, -9.81f}), "init physics for dynamic entity test");
        scripts.setPhysics(&physics);
        scripts.setBasePath(tempDir.string());
        scripts.bindScene(scene);

        // C++ API
        const entt::entity cppNode = scripts.createEntity("CppNode", {{2.0f, 3.0f}, 0.0f, {1.0f, 1.0f}});
        check(cppNode != entt::null, "ScriptEngine::createEntity returns valid entity");
        const auto cppNodeId = scene.registry().get<kaira::runtime::IdComponent>(cppNode).id;

        kaira::shared::SpriteComponent spriteData;
        spriteData.size = {3.0f, 5.0f};
        check(scripts.addComponent(cppNode, spriteData), "C++ addComponent sprite");
        check(scripts.hasComponent(cppNode, "sprite"), "C++ hasComponent sprite");
        check(approxEqual(scene.registry().get<kaira::runtime::SpriteComponent>(cppNode).size.x, 3.0f), "C++ sprite size preserved");
        check(scripts.removeComponent(cppNode, "sprite"), "C++ removeComponent sprite");
        check(!scripts.hasComponent(cppNode, "sprite"), "C++ sprite removed");

        kaira::shared::RigidBody2DComponent rbData;
        check(scripts.addComponent(cppNode, rbData), "C++ addComponent rigid_body2d");
        check(physics.hasBody(cppNodeId), "adding rigid_body2d creates physics body");
        check(scripts.removeComponent(cppNode, "rigid_body2d"), "C++ removeComponent rigid_body2d");
        check(!physics.hasBody(cppNodeId), "removing rigid_body2d destroys physics body");

        // child collider shapes attach to parent body and survive sibling add/remove
        kaira::shared::StaticBody2DComponent staticData;
        check(scripts.addComponent(cppNode, staticData), "C++ addComponent static_body2d");
        const entt::entity colA = scripts.createEntity("ColA", {{0.0f, 0.0f}, 0.0f, {1.0f, 1.0f}}, cppNodeId);
        const entt::entity colB = scripts.createEntity("ColB", {{10.0f, 0.0f}, 0.0f, {1.0f, 1.0f}}, cppNodeId);
        const auto colAId = scene.registry().get<kaira::runtime::IdComponent>(colA).id;
        const auto colBId = scene.registry().get<kaira::runtime::IdComponent>(colB).id;
        kaira::shared::Collider2DComponent boxCol;
        boxCol.shape = kaira::shared::Collider2DShape::Box;
        boxCol.size = {2.0f, 2.0f};
        check(scripts.addComponent(colA, boxCol), "C++ addComponent child collider A");
        const auto hitA1 = physics.raycastClosest({2.0f, 0.0f}, {0.0f, 10.0f});
        check(hitA1.hit && hitA1.entity == colAId, "child collider A attached to parent physics body");

        check(scripts.addComponent(colB, boxCol), "C++ addComponent child collider B");
        const auto hitA2 = physics.raycastClosest({2.0f, 0.0f}, {0.0f, 10.0f});
        const auto hitB2 = physics.raycastClosest({12.0f, 0.0f}, {0.0f, 10.0f});
        check(hitA2.hit && hitA2.entity == colAId, "sibling collider B preserves collider A");
        check(hitB2.hit && hitB2.entity == colBId, "child collider B attached to parent physics body");

        check(scripts.removeComponent(colA, "collider2d"), "C++ removeComponent child collider A");
        const auto hitA3 = physics.raycastClosest({2.0f, 0.0f}, {0.0f, 10.0f});
        const auto hitB3 = physics.raycastClosest({12.0f, 0.0f}, {0.0f, 10.0f});
        check(!hitA3.hit, "removing child collider A removes its shape");
        check(hitB3.hit && hitB3.entity == colBId, "removing child collider A preserves collider B");

        // removing one body component preserves the physics body when another remains
        check(scripts.addComponent(cppNode, rbData), "C++ addComponent rigid_body2d alongside static_body2d");
        check(scripts.removeComponent(cppNode, "static_body2d"), "C++ removeComponent static_body2d");
        check(physics.hasBody(cppNodeId), "removing static_body2d keeps body while rigid_body2d remains");
        check(scripts.removeComponent(cppNode, "rigid_body2d"), "C++ removeComponent remaining rigid_body2d");
        check(!physics.hasBody(cppNodeId), "removing last body component destroys body");

        // adding a second camera2d does not reset shake state on an existing camera
        const entt::entity cam1 = scripts.createEntity("Cam1");
        kaira::shared::Camera2DComponent camData;
        check(scripts.addComponent(cam1, camData), "C++ addComponent first camera2d");
        auto &cam1Comp = scene.registry().get<kaira::runtime::Camera2DComponent>(cam1);
        cam1Comp.trauma = 0.75f;
        const entt::entity cam2 = scripts.createEntity("Cam2");
        check(scripts.addComponent(cam2, camData), "C++ addComponent second camera2d");
        check(approxEqual(cam1Comp.trauma, 0.75f), "adding second camera2d preserves first camera shake state");

        // Lua API
        logs.clear();
        errors.clear();
        const entt::entity driver = scripts.createEntity("Driver");
        check(scripts.loadScriptString(scene,
                                       driver,
                                       R"lua(
function onReady()
    local box = scene.createEntity("Box", 4.0, 2.0, 0.5)
    assert(box ~= nil)
    assert(box:getName() == "Box")
    local x, y = box:getPosition()
    assert(math.abs(x - 4.0) < 0.001 and math.abs(y - 2.0) < 0.001)

    assert(not box:hasComponent("sprite"))
    assert(box:addComponent("sprite", { color = { 1, 0.25, 0.5, 1 }, size = { 2, 1 }, layer = 3 }))
    assert(box:hasComponent("sprite"))

    assert(box:addComponent("point_light2d", { intensity = 2.0, radius = 8.0, castShadows = true }))
    assert(box:hasComponent("point_light2d"))

    assert(box:addComponent("particle_emitter2d", { maxParticles = 32, emissionRate = 10.0 }))
    assert(box:hasComponent("particle_emitter2d"))

    assert(box:addComponent("rigid_body2d", { gravityScale = 0.5, mass = 2.0 }))
    assert(box:hasComponent("rigid_body2d"))

    local col = scene.createEntity("BoxCollider", 0.0, 0.0, 0.0, box)
    assert(col:getParent() ~= nil)
    assert(col:addComponent("collider2d", { shape = "box", size = { 2, 1 } }))
    assert(col:hasComponent("collider2d"))
    assert(col:removeComponent("collider2d"))
    assert(not col:hasComponent("collider2d"))

    assert(box:addComponent("script", { scriptPath = "dyn.lua" }))
    assert(box:hasComponent("script"))
    assert(box:removeComponent("script"))
    assert(not box:hasComponent("script"))

    assert(box:removeComponent("sprite"))
    assert(not box:hasComponent("sprite"))
    assert(not box:removeComponent("sprite"))

    -- strictly snake_case: PascalCase must fail and log error
    assert(not box:addComponent("RigidBody2D", {}))
    assert(not box:removeComponent("RigidBody2D"))
    assert(not box:hasComponent("RigidBody2D"))
end
)lua",
                                       "dynamic_nodes.lua"),
              "load dynamic entities Lua test script");

        const entt::entity boxEntity = [&scene]() {
            const auto view = scene.registry().view<kaira::runtime::NameComponent>();
            for (const entt::entity e : view) {
                if (view.get<kaira::runtime::NameComponent>(e).name == "Box") {
                    return e;
                }
            }
            return entt::entity{entt::null};
        }();
        check(boxEntity != entt::null, "Lua scene.createEntity created Box");
        const auto boxId = scene.registry().get<kaira::runtime::IdComponent>(boxEntity).id;
        check(physics.hasBody(boxId), "Lua rigid_body2d created physics body");
        check(scripts.hasComponent(boxEntity, "point_light2d"), "Box has point_light2d");
        check(approxEqual(scene.registry().get<kaira::runtime::PointLight2DComponent>(boxEntity).radius, 8.0f), "Lua point_light2d radius set");
        check(scripts.hasComponent(boxEntity, "particle_emitter2d"), "Box has particle_emitter2d");
        check(!scripts.hasComponent(boxEntity, "sprite"), "Box sprite removed by Lua");
        check(!errors.empty(), "PascalCase component name logged an error");

        bool sawDynReady = false;
        bool sawDynDestroy = false;
        for (const auto &entry : logs) {
            if (entry == "dyn_ready:Box") {
                sawDynReady = true;
            }
            if (entry == "dyn_destroy:Box") {
                sawDynDestroy = true;
            }
        }
        check(sawDynReady, "Lua addComponent script called onReady");
        check(sawDynDestroy, "Lua removeComponent script called onDestroy");

        // verify previously omitted addComponent option fields
        {
            std::ofstream out(tempDir / "props.lua");
            out << R"lua(
exports {
    speed = { type = "float", default = 1.0 },
    tag = { type = "string", default = "default" },
}
function onReady()
    log("props_ready:" .. tostring(props.speed) .. ":" .. tostring(props.tag))
end
)lua";
        }
        const entt::entity richDriver = scripts.createEntity("RichDriver");
        check(scripts.loadScriptString(scene,
                                       richDriver,
                                       R"lua(
function onReady()
    local rich = scene.createEntity("Rich", 0.0, 0.0, 0.0)
    assert(rich:addComponent("sprite", {
        shaderParams = {
            strength = 0.75,
            offset = { 0.5, 0.25 },
            tint = { 1.0, 0.5, 0.25, 1.0 },
        },
    }))
    assert(rich:addComponent("animated_sprite2d", {
        columns = 4,
        rows = 2,
        defaultClip = "run",
        autoplay = true,
        clips = {
            { name = "idle", startFrame = 0, endFrame = 1, fps = 6, loop = true },
            { name = "run", startFrame = 2, endFrame = 5, fps = 12, loop = true },
        },
    }))
    assert(rich:addComponent("animation_player", {
        defaultClip = "slide",
        autoplay = false,
        clips = {
            {
                name = "slide",
                duration = 2.0,
                loop = true,
                speed = 1.5,
                tracks = {
                    {
                        propertyPath = "pos",
                        interpolation = "linear",
                        keyframes = {
                            { time = 0.0, value = { 0.0, 0.0 } },
                            { time = 2.0, value = { 4.0, 0.0 } },
                        },
                    },
                },
            },
        },
    }))
    assert(rich:addComponent("tilemap", {
        mapPath = "maps/level.tmx",
        textureFilter = "nearest",
    }))
    assert(rich:addComponent("script", {
        scriptPath = "props.lua",
        properties = {
            speed = 9.5,
            tag = "enemy",
        },
    }))
end
)lua",
                                       "rich_components.lua"),
              "load rich addComponent options test script");

        const entt::entity richEntity = [&scene]() {
            const auto view = scene.registry().view<kaira::runtime::NameComponent>();
            for (const entt::entity e : view) {
                if (view.get<kaira::runtime::NameComponent>(e).name == "Rich") {
                    return e;
                }
            }
            return entt::entity{entt::null};
        }();
        check(richEntity != entt::null, "Rich entity created");
        const auto &richSprite = scene.registry().get<kaira::runtime::SpriteComponent>(richEntity);
        check(richSprite.shaderParams.size() == 3, "Lua sprite shaderParams parsed");
        const auto &richAnim = scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(richEntity);
        check(richAnim.clips.size() == 2 && richAnim.clips[1].name == "run", "Lua animated_sprite2d clips parsed");
        const auto &richPlayer = scene.registry().get<kaira::runtime::AnimationPlayerComponent>(richEntity);
        check(richPlayer.clips.size() == 1 && richPlayer.clips[0].tracks.size() == 1 && richPlayer.clips[0].tracks[0].keyframes.size() == 2,
              "Lua animation_player clips/tracks/keyframes parsed");
        const auto &richTilemap = scene.registry().get<kaira::runtime::TilemapComponent>(richEntity);
        check(richTilemap.textureFilter == kaira::shared::TextureFilterOverride::Nearest, "Lua tilemap textureFilter parsed");
        const auto &richScript = scene.registry().get<kaira::runtime::ScriptComponent>(richEntity);
        check(richScript.properties.size() == 2, "Lua script properties parsed");
        bool sawPropsReady = false;
        for (const auto &entry : logs) {
            if (entry == "props_ready:9.5:enemy") {
                sawPropsReady = true;
            }
        }
        check(sawPropsReady, "Lua addComponent script applied property overrides before onReady");

        scripts.clearScene();
        scripts.setPhysics(nullptr);
        scripts.setBasePath({});
        fs::remove_all(tempDir, ec);
    }

    // editor-equivalent Entity property getters and setters
    {
        kaira::runtime::RuntimeScene scene;
        const entt::entity spriteEntity = scene.createEntity("SpriteNode");
        auto &sprite = scene.addComponent<kaira::runtime::SpriteComponent>(spriteEntity);
        sprite.color = {0.2f, 0.4f, 0.6f, 0.8f};
        sprite.size = {2.0f, 3.0f};
        sprite.layer = 5;
        sprite.texturePath = "textures/hero.png";

        const entt::entity tilemapEntity = scene.createEntity("TilemapNode");
        auto &tilemap = scene.addComponent<kaira::runtime::TilemapComponent>(tilemapEntity);
        tilemap.tint = {1.0f, 1.0f, 1.0f, 1.0f};
        tilemap.baseLayer = 1;
        tilemap.visible = true;

        const entt::entity lightEntity = scene.createEntity("LightNode");
        auto &light = scene.addComponent<kaira::runtime::PointLight2DComponent>(lightEntity);
        light.color = {1.0f, 0.5f, 0.25f, 1.0f};
        light.intensity = 2.5f;
        light.radius = 6.0f;
        light.falloff = 1.5f;
        light.castShadows = true;

        const entt::entity occEntity = scene.createEntity("OccluderNode");
        scene.addComponent<kaira::runtime::LightOccluder2DComponent>(occEntity);

        const entt::entity camA = scene.createEntity("CamA");
        auto &camAComp = scene.addComponent<kaira::runtime::Camera2DComponent>(camA);
        camAComp.zoom = 1.0f;
        camAComp.primary = true;
        const entt::entity camB = scene.createEntity("CamB");
        auto &camBComp = scene.addComponent<kaira::runtime::Camera2DComponent>(camB);
        camBComp.zoom = 2.0f;
        camBComp.primary = false;

        const entt::entity animEntity = scene.createEntity("AnimNode");
        auto &player = scene.addComponent<kaira::runtime::AnimationPlayerComponent>(animEntity);
        kaira::shared::PropertyAnimationClip clip;
        clip.name = "bump";
        clip.duration = 1.0f;
        clip.loop = false;
        clip.speed = 1.0f;
        player.clips.push_back(std::move(clip));

        logs.clear();
        errors.clear();
        scripts.bindScene(scene);
        const entt::entity driver = scripts.createEntity("Driver");
        check(scripts.loadScriptString(scene,
                                       driver,
                                       R"lua(
function onReady()
local sp = scene.findEntityByName("SpriteNode")
assert(sp ~= nil)
local r, g, b, a = sp:getColor()
assert(math.abs(r - 0.2) < 0.001 and math.abs(a - 0.8) < 0.001)
sp:setColor(0.9, 0.8, 0.7, 0.5)
r, g, b, a = sp:getColor()
assert(math.abs(r - 0.9) < 0.001 and math.abs(a - 0.5) < 0.001)

assert(sp:isVisible() == true)
sp:setVisible(false)
assert(sp:isVisible() == false)

assert(sp:getFlipX() == false and sp:getFlipY() == false)
assert(sp:setFlipX(true) and sp:setFlipY(true))
assert(sp:getFlipX() == true and sp:getFlipY() == true)

local w, h = sp:getSpriteSize()
assert(math.abs(w - 2.0) < 0.001 and math.abs(h - 3.0) < 0.001)
assert(sp:setSpriteSize(4.0, 5.0))
w, h = sp:getSpriteSize()
assert(math.abs(w - 4.0) < 0.001 and math.abs(h - 5.0) < 0.001)

assert(sp:getSpriteLayer() == 5)
assert(sp:setSpriteLayer(9))
assert(sp:getSpriteLayer() == 9)

assert(sp:getTexture() == "textures/hero.png")
assert(sp:setTexture("textures/alt.png"))
assert(sp:getTexture() == "textures/alt.png")
assert(sp:setTexture(nil))
assert(sp:getTexture() == nil)

local tm = scene.findEntityByName("TilemapNode")
assert(tm:isVisible() == true)
tm:setVisible(false)
assert(tm:isVisible() == false)
assert(tm:setTilemapTint(0.5, 0.6, 0.7, 0.8))
local tr, tg, tb, ta = tm:getTilemapTint()
assert(math.abs(tr - 0.5) < 0.001 and math.abs(ta - 0.8) < 0.001)
assert(tm:getTilemapBaseLayer() == 1)
assert(tm:setTilemapBaseLayer(-3))
assert(tm:getTilemapBaseLayer() == -3)

local lt = scene.findEntityByName("LightNode")
local lr, lg, lb = lt:getLightColor()
assert(math.abs(lr - 1.0) < 0.001 and math.abs(lg - 0.5) < 0.001 and math.abs(lb - 0.25) < 0.001)
assert(math.abs(lt:getLightIntensity() - 2.5) < 0.001)
assert(math.abs(lt:getLightRadius() - 6.0) < 0.001)
assert(math.abs(lt:getLightFalloff() - 1.5) < 0.001)
assert(lt:setLightFalloff(2.25))
assert(math.abs(lt:getLightFalloff() - 2.25) < 0.001)
assert(lt:getLightCastShadows() == true)

local oc = scene.findEntityByName("OccluderNode")
assert(oc:isOccluderEnabled() == true)
assert(oc:setOccluderEnabled(false))
assert(oc:isOccluderEnabled() == false)

local ca = scene.findEntityByName("CamA")
local cb = scene.findEntityByName("CamB")
assert(ca:isCameraPrimary() == true and cb:isCameraPrimary() == false)
assert(cb:setCameraPrimary(true))
assert(ca:isCameraPrimary() == false and cb:isCameraPrimary() == true)
assert(cb:setCameraZoom(3.5))
assert(math.abs(cb:getCameraZoom() - 3.5) < 0.001)
assert(cb:isCameraIgnoreRotation() == false)
assert(cb:setCameraIgnoreRotation(true))
assert(cb:isCameraIgnoreRotation() == true)

local an = scene.findEntityByName("AnimNode")
assert(an:getPropertyAnimation() == nil)
assert(an:isPropertyAnimationPlaying() == false)
assert(math.abs(an:getPropertyAnimationSpeedScale() - 1.0) < 0.001)
assert(an:setPropertyAnimationSpeedScale(2.5))
assert(math.abs(an:getPropertyAnimationSpeedScale() - 2.5) < 0.001)
assert(an:playPropertyAnimation("bump", true))
assert(an:getPropertyAnimation() == "bump")
assert(an:isPropertyAnimationPlaying() == true)

-- negative checks on a entity without these components
assert(not oc:setFlipX(true))
assert(not oc:getFlipX())
assert(oc:getColor() == nil)
assert(oc:getSpriteSize() == nil)
assert(oc:getSpriteLayer() == nil)
assert(oc:getTexture() == nil)
assert(oc:getTilemapTint() == nil)
assert(oc:getTilemapBaseLayer() == nil)
assert(oc:getLightColor() == nil)
assert(oc:getLightIntensity() == nil)
assert(oc:getLightRadius() == nil)
assert(oc:getLightFalloff() == nil)
assert(oc:getCameraZoom() == nil)
assert(oc:getPropertyAnimation() == nil)
assert(oc:getPropertyAnimationSpeedScale() == nil)
log("editor_props_ok")
end
)lua",
                                       "node_editor_properties.lua"),
              "load entity editor properties Lua test script");
        check(errors.empty(), "entity editor properties script had no errors");
        bool sawEditorPropsOk = false;
        for (const auto &entry : logs) {
            if (entry == "editor_props_ok") {
                sawEditorPropsOk = true;
            }
        }
        check(sawEditorPropsOk, "entity editor properties assertions ran and passed");

        scripts.clearScene();
    }

    // entity:setParent / entity:getChildren / entity:findChild
    {
        kaira::shared::Scene hierShared;
        auto &rootA = hierShared.createEntity("RootA");
        rootA.transform.position = {10.0f, 0.0f};
        const auto rootAId = rootA.id;
        auto &rootB = hierShared.createEntity("RootB");
        rootB.transform.position = {2.0f, 3.0f};
        auto &leaf = hierShared.createEntity("Leaf");
        leaf.transform.position = {1.0f, 1.0f};

        kaira::runtime::RuntimeScene hierScene;
        check(hierScene.instantiate(hierShared), "instantiate hierarchy script test scene");
        const entt::entity rootAEntity = hierScene.findEntity(rootAId);

        logs.clear();
        errors.clear();
        scripts.bindScene(hierScene);
        check(scripts.loadScriptString(hierScene,
                                       rootAEntity,
                                       R"lua(
function onReady()
    local b = scene.findEntityByName("RootB")
    local leaf = scene.findEntityByName("Leaf")
    assert(#entity:getChildren() == 0)
    assert(entity:findChild("RootB") == nil)

    assert(b:setParent(entity) == true)
    assert(leaf:setParent(b) == true)
    assert(b:getParent():getName() == "RootA")
    assert(leaf:getParent():getName() == "RootB")

    local children = entity:getChildren()
    assert(#children == 1 and children[1]:getName() == "RootB")
    assert(entity:findChild("RootB") ~= nil)
    assert(entity:findChild("Leaf") == nil)
    assert(entity:findChild("Leaf", true):getName() == "Leaf")
    assert(entity:findByPath("RootB/Leaf"):getName() == "Leaf")
    assert(entity:findByPath("./RootB/Leaf/.."):getName() == "RootB")
    assert(entity:findByPath("RootB/Missing") == nil)
    assert(leaf:isDescendantOf(entity) == true)
    assert(leaf:isDescendantOf(b) == true)
    assert(entity:isDescendantOf(leaf) == false)
    assert(entity:isDescendantOf(entity) == false)

    local wx, wy = leaf:getWorldPosition()
    assert(math.abs(wx - 13.0) < 0.001 and math.abs(wy - 4.0) < 0.001)

    -- cycle and self-parenting are rejected
    assert(entity:setParent(entity) == false)
    assert(entity:setParent(b) == false)
    assert(entity:setParent(leaf) == false)

    -- detach to root
    assert(b:setParent(nil) == true)
    assert(b:getParent() == nil)
    assert(#entity:getChildren() == 0)

    local wx2, wy2 = leaf:getWorldPosition()
    assert(math.abs(wx2 - 3.0) < 0.001 and math.abs(wy2 - 4.0) < 0.001)

    -- reparent with keepWorld = true preserves world position and adjusts local position
    assert(b:setParent(entity, true) == true)
    local bwx, bwy = b:getWorldPosition()
    local blx, bly = b:getPosition()
    assert(math.abs(bwx - 2.0) < 0.001 and math.abs(bwy - 3.0) < 0.001)
    assert(math.abs(blx - (-8.0)) < 0.001 and math.abs(bly - 3.0) < 0.001)

    assert(entity:isVisibleInHierarchy() == true)
    assert(b:isVisibleInHierarchy() == true)
    assert(entity:isEnabledInHierarchy() == true)
    assert(b:isEnabledInHierarchy() == true)
    assert(entity:isVisible() == true)
    assert(entity:isEnabled() == true)
    entity:setVisible(false)
    assert(entity:isVisible() == false)
    assert(b:isVisibleInHierarchy() == false)
    entity:setVisible(true)
    assert(b:isVisibleInHierarchy() == true)
    assert(entity:setEnabled(false) == true)
    assert(entity:isEnabled() == false)
    assert(b:isEnabledInHierarchy() == false)
    assert(entity:setEnabled(true) == true)
    assert(b:isEnabledInHierarchy() == true)
    assert(entity:addComponent("sprite", { visible = false }) == true)
    assert(entity:isVisibleInHierarchy() == false)
    assert(b:isVisibleInHierarchy() == false)
    assert(leaf:isVisibleInHierarchy() == false)

    log("hierarchy_api_ok")
end
)lua",
                                       "hierarchy_api.lua"),
              "load hierarchy API Lua test script");
        check(errors.empty(), "hierarchy API script had no errors");
        bool sawHierarchyOk = false;
        for (const auto &entry : logs) {
            if (entry == "hierarchy_api_ok") {
                sawHierarchyOk = true;
            }
        }
        check(sawHierarchyOk, "hierarchy API assertions ran and passed");
        scripts.clearScene();
    }

    scripts.shutdown();
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
