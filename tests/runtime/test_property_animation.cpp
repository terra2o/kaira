// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/property_animation.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"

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

void testTrackEvaluation()
{
    kaira::shared::PropertyAnimationTrack emptyTrack;
    check(!kaira::runtime::evaluatePropertyTrack(emptyTrack, 0.5).has_value(), "empty track returns nullopt");

    kaira::shared::PropertyAnimationTrack floatTrack;
    floatTrack.interpolation = kaira::shared::PropertyAnimationInterpolation::Linear;
    floatTrack.keyframes = {
        {0.0f, 0.0f},
        {2.0f, 10.0f},
    };
    check(approx(std::get<float>(*kaira::runtime::evaluatePropertyTrack(floatTrack, -1.0)), 0.0f), "clamps before first keyframe");
    check(approx(std::get<float>(*kaira::runtime::evaluatePropertyTrack(floatTrack, 1.0)), 5.0f), "linearly interpolates float");
    check(approx(std::get<float>(*kaira::runtime::evaluatePropertyTrack(floatTrack, 5.0)), 10.0f), "clamps after last keyframe");

    kaira::shared::PropertyAnimationTrack stepTrack = floatTrack;
    stepTrack.interpolation = kaira::shared::PropertyAnimationInterpolation::Step;
    check(approx(std::get<float>(*kaira::runtime::evaluatePropertyTrack(stepTrack, 1.9)), 0.0f), "step interpolation holds previous keyframe");

    kaira::shared::PropertyAnimationTrack vec2Track;
    vec2Track.keyframes = {
        {0.0f, kaira::shared::Vec2{0.0f, 2.0f}},
        {1.0f, kaira::shared::Vec2{4.0f, 10.0f}},
    };
    const auto v2 = std::get<kaira::shared::Vec2>(*kaira::runtime::evaluatePropertyTrack(vec2Track, 0.5));
    check(approx(v2.x, 2.0f) && approx(v2.y, 6.0f), "linearly interpolates Vec2");

    kaira::shared::PropertyAnimationTrack vec4Track;
    vec4Track.keyframes = {
        {0.0f, kaira::shared::Vec4{1.0f, 0.0f, 0.0f, 1.0f}},
        {1.0f, kaira::shared::Vec4{0.0f, 1.0f, 0.5f, 0.0f}},
    };
    const auto v4 = std::get<kaira::shared::Vec4>(*kaira::runtime::evaluatePropertyTrack(vec4Track, 0.5));
    check(approx(v4.x, 0.5f) && approx(v4.y, 0.5f) && approx(v4.z, 0.25f) && approx(v4.w, 0.5f), "linearly interpolates Vec4");

    kaira::shared::PropertyAnimationTrack boolTrack;
    boolTrack.keyframes = {
        {0.0f, false},
        {0.5f, true},
    };
    check(!std::get<bool>(*kaira::runtime::evaluatePropertyTrack(boolTrack, 0.4)), "bool holds false before keyframe");
    check(std::get<bool>(*kaira::runtime::evaluatePropertyTrack(boolTrack, 0.5)), "bool switches at keyframe");
}

void testMultiEntityPlaybackAndSignals()
{
    kaira::shared::Scene sharedScene;
    auto &root = sharedScene.createEntity("Door");
    root.setComponent(kaira::shared::SpriteComponent{});
    root.setComponent(kaira::shared::ScriptComponent{"", {{"speed", 1.0f}}});
    const auto rootId = root.id;

    auto &child = sharedScene.createEntity("Glow", rootId);
    child.setComponent(kaira::shared::SpriteComponent{});
    const auto childId = child.id;

    kaira::shared::AnimationPlayerComponent player;
    player.defaultClip = "open";
    player.autoplay = true;

    kaira::shared::PropertyAnimationClip openClip;
    openClip.name = "open";
    openClip.duration = 1.0f;
    openClip.loop = false;
    openClip.speed = 1.0f;

    // targetEntityId == 0 targets owning entity
    openClip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 0,
        .propertyPath = "pos",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, kaira::shared::Vec2{0.0f, 0.0f}}, {1.0f, kaira::shared::Vec2{10.0f, 0.0f}}},
    });
    openClip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 0,
        .propertyPath = "rot",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, 0.0f}, {1.0f, 2.0f}},
    });
    openClip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 0,
        .propertyPath = "script.speed",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, 1.0f}, {1.0f, 5.0f}},
    });
    // cross-entity track targeting child sprite
    openClip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = childId,
        .propertyPath = "sprite.color",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, kaira::shared::Vec4{0.0f, 0.0f, 0.0f, 1.0f}}, {1.0f, kaira::shared::Vec4{1.0f, 0.5f, 0.0f, 1.0f}}},
    });
    openClip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = childId,
        .propertyPath = "sprite.visible",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Step,
        .keyframes = {{0.0f, false}, {0.5f, true}},
    });
    // missing target must be skipped safely without affecting other tracks
    openClip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 99999,
        .propertyPath = "pos",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, kaira::shared::Vec2{1.0f, 1.0f}}},
    });

    player.clips.push_back(std::move(openClip));
    sharedScene.findEntity(rootId)->setComponent(std::move(player));

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(sharedScene), "instantiate scene with AnimationPlayer");

    kaira::runtime::ScriptEngine scripts;
    check(scripts.init(), "init ScriptEngine");
    const entt::entity rootHandle = scene.findEntity(rootId);
    const entt::entity childHandle = scene.findEntity(childId);

    std::vector<std::string> logs;
    scripts.setLogCallback([&logs](kaira::runtime::ScriptLogLevel, const std::string &msg) {
        logs.push_back(msg);
    });
    check(scripts.loadScriptString(scene,
                                   rootHandle,
                                   R"lua(
function onUpdate(dt)
    log("speed:" .. tostring(props.speed))
end
)lua",
                                   "door.lua"),
          "load door script");

    kaira::runtime::SignalDispatcher signals;
    int finishedCount = 0;
    std::string finishedClip;
    signals.connect(rootId, "property_animation_finished", [&](std::span<const kaira::runtime::SignalArg> args) {
        ++finishedCount;
        if (!args.empty()) {
            if (const auto *name = std::get_if<std::string>(&args[0])) {
                finishedClip = *name;
            }
        }
    });

    kaira::runtime::initializePropertyAnimations(scene, &scripts);
    check(scene.registry().get<kaira::runtime::AnimationPlayerComponent>(rootHandle).playing, "autoplay starts playback");
    check(!scene.registry().get<kaira::runtime::SpriteComponent>(childHandle).visible, "autoplay applies initial child sprite visibility");

    kaira::runtime::updatePropertyAnimations(scene, 0.5, &scripts, &signals);
    check(approx(scene.registry().get<kaira::runtime::TransformComponent>(rootHandle).local.position.x, 5.0f), "midway owner pos x");
    check(approx(scene.registry().get<kaira::runtime::TransformComponent>(rootHandle).local.rotation, 1.0f), "midway owner rot");
    check(approx(scene.registry().get<kaira::runtime::SpriteComponent>(childHandle).color.x, 0.5f), "midway child sprite color r");
    check(scene.registry().get<kaira::runtime::SpriteComponent>(childHandle).visible, "midway child sprite becomes visible");
    scripts.update(0.016);
    check(!logs.empty() && logs.back().starts_with("speed:3"), "script props.speed updated live");

    kaira::runtime::pausePropertyAnimation(scene, rootHandle);
    kaira::runtime::updatePropertyAnimations(scene, 0.5, &scripts, &signals);
    check(approx(scene.registry().get<kaira::runtime::TransformComponent>(rootHandle).local.position.x, 5.0f), "paused animation does not advance");

    check(kaira::runtime::playPropertyAnimation(scene, rootHandle, "open", false, &scripts), "resume playback");
    kaira::runtime::updatePropertyAnimations(scene, 0.6, &scripts, &signals);
    check(approx(scene.registry().get<kaira::runtime::TransformComponent>(rootHandle).local.position.x, 10.0f), "clamps at clip end");
    check(!scene.registry().get<kaira::runtime::AnimationPlayerComponent>(rootHandle).playing, "one-shot stops at end");
    check(finishedCount == 1 && finishedClip == "open", "property_animation_finished emitted once with clip name");

    kaira::runtime::updatePropertyAnimations(scene, 1.0, &scripts, &signals);
    check(finishedCount == 1, "property_animation_finished does not repeat");

    check(kaira::runtime::seekPropertyAnimation(scene, rootHandle, 0.25, &scripts), "seek rewinds clip");
    check(approx(scene.registry().get<kaira::runtime::TransformComponent>(rootHandle).local.position.x, 2.5f), "seek updates owner transform");
    check(approx(scene.registry().get<kaira::runtime::SpriteComponent>(childHandle).color.x, 0.25f), "seek updates child sprite color");

    check(kaira::runtime::stopPropertyAnimation(scene, rootHandle, &scripts), "stop resets clip");
    check(approx(scene.registry().get<kaira::runtime::TransformComponent>(rootHandle).local.position.x, 0.0f), "stop applies time 0");

    scripts.shutdown();
}

void testLoopingClip()
{
    kaira::shared::Scene sharedScene;
    auto &entity = sharedScene.createEntity("Spinner");
    const auto entityId = entity.id;

    kaira::shared::AnimationPlayerComponent player;
    kaira::shared::PropertyAnimationClip clip;
    clip.name = "spin";
    clip.duration = 1.0f;
    clip.loop = true;
    clip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 0,
        .propertyPath = "scale",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, kaira::shared::Vec2{1.0f, 1.0f}}, {1.0f, kaira::shared::Vec2{3.0f, 3.0f}}},
    });
    player.clips.push_back(std::move(clip));
    entity.setComponent(std::move(player));

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(sharedScene), "instantiate looping scene");
    const entt::entity handle = scene.findEntity(entityId);

    check(kaira::runtime::playPropertyAnimation(scene, handle, "spin"), "start looping clip");
    kaira::runtime::updatePropertyAnimations(scene, 1.25);
    const auto &transform = scene.registry().get<kaira::runtime::TransformComponent>(handle);
    check(approx(transform.local.scale.x, 1.5f), "loop wraps playback time modulo duration");
    check(scene.registry().get<kaira::runtime::AnimationPlayerComponent>(handle).playing, "looping clip stays playing");
}

} // namespace

int main()
{
    testTrackEvaluation();
    testMultiEntityPlaybackAndSignals();
    testLoopingClip();
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
