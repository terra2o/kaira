// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/tween.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int gFailures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++gFailures;
    }
}

bool approx(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

void testEasingCurves()
{
    using kaira::runtime::EaseType;
    using kaira::runtime::evaluateEase;

    const EaseType allCurves[] = {
        EaseType::Linear,
        EaseType::QuadIn,
        EaseType::QuadOut,
        EaseType::QuadInOut,
        EaseType::CubicIn,
        EaseType::CubicOut,
        EaseType::CubicInOut,
        EaseType::SineIn,
        EaseType::SineOut,
        EaseType::SineInOut,
        EaseType::ExpoIn,
        EaseType::ExpoOut,
        EaseType::ExpoInOut,
        EaseType::BackIn,
        EaseType::BackOut,
        EaseType::BackInOut,
        EaseType::BounceOut,
    };

    for (const EaseType ease : allCurves) {
        check(approx(evaluateEase(ease, 0.0f), 0.0f, 1e-3f), "ease starts at 0");
        check(approx(evaluateEase(ease, 1.0f), 1.0f, 1e-3f), "ease ends at 1");
        check(approx(evaluateEase(ease, -1.0f), 0.0f, 1e-3f), "ease clamps below 0");
        check(approx(evaluateEase(ease, 2.0f), 1.0f, 1e-3f), "ease clamps above 1");
    }

    check(approx(evaluateEase(EaseType::Linear, 0.5f), 0.5f), "linear midpoint is 0.5");
    check(approx(evaluateEase(EaseType::QuadIn, 0.5f), 0.25f), "quad in midpoint is 0.25");
    check(approx(evaluateEase(EaseType::QuadOut, 0.5f), 0.75f), "quad out midpoint is 0.75");
    check(evaluateEase(EaseType::BackOut, 0.5f) > 1.0f, "back out overshoots past 1.0");
    check(evaluateEase(EaseType::BackIn, 0.25f) < 0.0f, "back in undershoots below 0.0");

    EaseType parsed = EaseType::Linear;
    check(kaira::runtime::easeTypeFromString("quad_out", parsed) && parsed == EaseType::QuadOut, "parses snake_case ease");
    check(kaira::runtime::easeTypeFromString("CubicInOut", parsed) && parsed == EaseType::CubicInOut, "parses PascalCase ease");
    check(!kaira::runtime::easeTypeFromString("not_an_ease", parsed), "rejects unknown ease name");
}

void testSequentialAndParallelSteps()
{
    kaira::runtime::TweenManager manager;
    float a = 0.0f;
    float b = 0.0f;
    std::vector<std::string> log;
    bool completed = false;

    auto tw = manager.createTween();
    tw->tweenFloat(0.0f,
                   10.0f,
                   1.0,
                   [&](float v) {
                       a = v;
                   })
        .parallel()
        .tweenFloat(0.0f,
                    20.0f,
                    0.5,
                    [&](float v) {
                        b = v;
                    })
        .tweenCallback([&]() {
            log.emplace_back("mid");
        })
        .tweenInterval(0.25)
        .tweenCallback([&]() {
            log.emplace_back("after_interval");
        })
        .onComplete([&]() {
            completed = true;
        });

    manager.update(0.5);
    check(approx(a, 5.0f), "parallel action a advances at 0.5s");
    check(approx(b, 20.0f), "shorter parallel action b finishes at 0.5s");
    check(log.empty(), "callback waits until both parallel actions finish");
    check(!completed, "not completed yet at 0.5s");

    manager.update(0.6);
    check(approx(a, 10.0f), "action a completes at 1.0s");
    check(log.size() == 1 && log[0] == "mid", "mid callback fired after step 1");
    check(!completed, "interval still remaining at 1.1s");

    manager.update(0.2);
    check(log.size() == 2 && log[1] == "after_interval", "callback fired after interval");
    check(completed, "onComplete fired");
    check(manager.activeCount() == 0, "finished tween removed from manager");
}

void testLoopsPauseKillAndNestedCreate()
{
    kaira::runtime::TweenManager manager;
    int ticks = 0;
    int completedCount = 0;
    bool spawnedFinished = false;

    auto tw = manager.createTween();
    tw->setLoops(2)
        .tweenInterval(0.2)
        .tweenCallback([&]() {
            ++ticks;
        })
        .onComplete([&]() {
            ++completedCount;
            auto nested = manager.createTween();
            nested->tweenInterval(0.1).onComplete([&]() {
                spawnedFinished = true;
            });
        });

    tw->pause();
    manager.update(1.0);
    check(ticks == 0 && tw->isPaused(), "paused tween does not advance");

    tw->resume();
    manager.update(0.25);
    check(ticks == 1 && completedCount == 0, "first loop completed");

    manager.update(0.25);
    check(ticks == 2 && completedCount == 1, "second loop fired onComplete");
    check(manager.activeCount() == 1, "nested tween remains tracked after parent finishes");

    manager.update(0.15);
    check(spawnedFinished, "nested tween created inside onComplete runs");
    check(manager.activeCount() == 0, "all tweens cleaned up");

    bool killedCompleted = false;
    auto endless = manager.createTween();
    endless->setLoops(-1).tweenInterval(0.1).onComplete([&]() {
        killedCompleted = true;
    });
    manager.update(0.35);
    check(manager.activeCount() == 1, "infinite loop stays active");
    check(manager.kill(endless->id()), "kill returns true for active tween");
    check(!killedCompleted, "killed tween does not fire onComplete");
    check(manager.activeCount() == 0, "killed tween removed from manager");
}

void testPropertyTweening()
{
    kaira::shared::Scene sceneData;
    auto &entityData = sceneData.createEntity("Target");
    entityData.transform.position = {0.0f, 0.0f};
    entityData.transform.rotation = 0.0f;
    entityData.transform.scale = {1.0f, 1.0f};
    entityData.setComponent(kaira::shared::SpriteComponent{});

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(sceneData), "runtime scene instantiates");
    const entt::entity entity = scene.findEntity(entityData.id);
    check(entity != entt::null, "target entity exists");

    kaira::runtime::TweenManager manager;
    auto tw = manager.createTween();
    tw->tweenProperty(scene, entity, "pos", kaira::shared::Vec2{4.0f, 8.0f}, 1.0)
        .parallel()
        .tweenProperty(scene, entity, "rot", 2.0f, 1.0)
        .parallel()
        .tweenProperty(scene, entity, "scale", kaira::shared::Vec2{3.0f, 5.0f}, 1.0)
        .parallel()
        .tweenProperty(scene, entity, "sprite.color", kaira::shared::Vec4{0.0f, 0.5f, 1.0f, 0.0f}, 1.0)
        .tweenProperty(scene, entity, "pos", kaira::shared::Vec2{10.0f, 8.0f}, 1.0);

    manager.update(0.5);
    const auto &tr = scene.registry().get<kaira::runtime::TransformComponent>(entity).local;
    const auto &sp = scene.registry().get<kaira::runtime::SpriteComponent>(entity);
    check(approx(tr.position.x, 2.0f) && approx(tr.position.y, 4.0f), "pos interpolates at 0.5s");
    check(approx(tr.rotation, 1.0f), "rot interpolates at 0.5s");
    check(approx(tr.scale.x, 2.0f) && approx(tr.scale.y, 3.0f), "scale interpolates at 0.5s");
    check(approx(sp.color.x, 0.5f) && approx(sp.color.w, 0.5f), "sprite.color interpolates at 0.5s");

    manager.update(1.0);
    // sequential pos tween captures live value (4, 8) lazily at 1.0s and advances halfway to (10, 8)
    check(approx(tr.position.x, 7.0f) && approx(tr.position.y, 8.0f), "chained pos tween starts from live end value");
}

void testLuaTweenBindings()
{
    kaira::shared::Scene sceneData;
    auto &entityData = sceneData.createEntity("Mover");
    entityData.transform.position = {0.0f, 0.0f};
    entityData.transform.scale = {1.0f, 1.0f};
    entityData.setComponent(kaira::shared::SpriteComponent{});

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(sceneData), "lua test scene instantiates");
    const entt::entity entity = scene.findEntity(entityData.id);

    kaira::runtime::TweenManager tweens;
    kaira::runtime::ScriptEngine scripts;
    std::vector<std::string> errors;
    scripts.setLogCallback([&](kaira::runtime::ScriptLogLevel level, const std::string &msg) {
        if (level == kaira::runtime::ScriptLogLevel::Error) {
            errors.push_back(msg);
        }
    });
    check(scripts.init(), "script engine initializes");
    scripts.setTweenManager(&tweens);

    const std::string luaSource = R"(
        exports({
            done = false,
            mid = false,
            energy = 0.0,
        })

        function onReady()
            active = tween.create()
                :setEase(Ease.Linear)
                :property(entity, "pos", {10, 20}, 1.0)
                :parallel()
                :property(entity, "scale", {2, 3}, 1.0, "quad_out")
                :parallel()
                :property(entity, "script.energy", 1.0, 1.0)
                :callback(function()
                    props.mid = true
                end)
                :onComplete(function()
                    props.done = true
                end)
        end
    )";

    auto &scriptComp = scene.registry().emplace<kaira::runtime::ScriptComponent>(entity);
    scriptComp.properties.push_back({"energy", 0.0f});

    check(scripts.loadScriptString(scene, entity, luaSource, "tween_test.lua"), "lua tween script loads");
    check(errors.empty(), "no lua errors on load");

    tweens.update(0.5);
    const auto &tr = scene.registry().get<kaira::runtime::TransformComponent>(entity).local;
    check(approx(tr.position.x, 5.0f) && approx(tr.position.y, 10.0f), "lua tween moves pos");
    check(approx(tr.scale.x, 1.75f) && approx(tr.scale.y, 2.5f), "lua tween applies string ease to scale");

    tweens.update(0.6);
    check(errors.empty(), "no lua errors during tween update");
    check(approx(tr.position.x, 10.0f) && approx(tr.position.y, 20.0f), "lua tween reaches target pos");
    check(tweens.activeCount() == 0, "lua tween removed when complete");

    scripts.clearScene();
    scripts.shutdown();
}

} // namespace

int main()
{
    testEasingCurves();
    testSequentialAndParallelSteps();
    testLoopsPauseKillAndNestedCreate();
    testPropertyTweening();
    testLuaTweenBindings();

    if (gFailures != 0) {
        std::cerr << gFailures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
