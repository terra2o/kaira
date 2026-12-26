// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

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
    check(!scripts.loadScriptString(runtimeScene, enemyHandle, "function broken(", "broken.lua"),
          "invalid lua fails cleanly");
    check(!errors.empty(), "syntax error routed as ScriptLogLevel::Error");

    scripts.clearScene();
    check(scripts.activeScriptCount() == 0, "clearScene removes all instances");

    bool sawReady = false;
    bool sawFound = false;
    bool sawDestroy = false;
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
    }
    check(sawReady, "logged ready:Player");
    check(sawFound, "logged found:Player");
    check(sawDestroy, "logged destroy:Player");

    scripts.shutdown();
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
