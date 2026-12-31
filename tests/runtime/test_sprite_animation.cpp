// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/sprite_animation.hpp"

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

bool approxEqual(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

kaira::runtime::RuntimeScene makeTestScene(kaira::shared::EntityId &outEntityId)
{
    kaira::shared::Scene sharedScene;
    auto &hero = sharedScene.createEntity("Hero");
    hero.setComponent(kaira::shared::SpriteComponent{});
    kaira::shared::AnimatedSprite2DComponent anim;
    anim.columns = 4;
    anim.rows = 2;
    anim.defaultClip = "idle";
    anim.autoplay = true;
    anim.clips.push_back({"idle", 0, 1, 4.0f, true});
    anim.clips.push_back({"run", 2, 5, 10.0f, true});
    anim.clips.push_back({"attack", 6, 7, 10.0f, false});
    hero.setComponent(anim);
    outEntityId = hero.id;

    kaira::runtime::RuntimeScene runtimeScene;
    check(runtimeScene.instantiate(sharedScene), "instantiate sprite animation scene");
    return runtimeScene;
}

void testGridUvComputation()
{
    const auto f0 = kaira::runtime::computeSheetFrameUv(0, 4, 2);
    check(approxEqual(f0.uvMin.x, 0.0f) && approxEqual(f0.uvMin.y, 0.0f), "frame 0 uvMin");
    check(approxEqual(f0.uvMax.x, 0.25f) && approxEqual(f0.uvMax.y, 0.5f), "frame 0 uvMax");

    const auto f5 = kaira::runtime::computeSheetFrameUv(5, 4, 2);
    check(approxEqual(f5.uvMin.x, 0.25f) && approxEqual(f5.uvMin.y, 0.5f), "frame 5 uvMin");
    check(approxEqual(f5.uvMax.x, 0.5f) && approxEqual(f5.uvMax.y, 1.0f), "frame 5 uvMax");

    // out-of-range frames clamp safely
    const auto fClamped = kaira::runtime::computeSheetFrameUv(99, 4, 2);
    check(approxEqual(fClamped.uvMin.x, 0.75f) && approxEqual(fClamped.uvMin.y, 0.5f), "clamped max frame uvMin");
}

void testAutoplayLoopingAndControls()
{
    kaira::shared::EntityId heroId = kaira::shared::kInvalidEntityId;
    kaira::runtime::RuntimeScene scene = makeTestScene(heroId);
    const entt::entity handle = scene.findEntity(heroId);
    kaira::runtime::SignalDispatcher signals;

    int finishedCount = 0;
    signals.connect(heroId, "animation_finished", [&](std::span<const kaira::runtime::SignalArg>) {
        ++finishedCount;
    });

    kaira::runtime::initializeSpriteAnimations(scene);
    const auto &animAfterInit = scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle);
    const auto &spriteAfterInit = scene.registry().get<kaira::runtime::SpriteComponent>(handle);
    check(animAfterInit.playing && animAfterInit.currentClip == "idle" && animAfterInit.currentFrame == 0, "autoplay started idle at frame 0");
    check(approxEqual(spriteAfterInit.uvMax.x, 0.25f), "initial frame UV applied");

    // idle is 4 FPS (0.25s/frame), frames [0, 1]
    kaira::runtime::updateSpriteAnimations(scene, 0.26, &signals);
    check(scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle).currentFrame == 1, "idle advanced to frame 1");

    kaira::runtime::updateSpriteAnimations(scene, 0.26, &signals);
    check(scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle).currentFrame == 0, "idle wrapped back to frame 0");
    check(finishedCount == 0, "looping clip never emits animation_finished");

    // pause freezes playback
    check(kaira::runtime::pauseSpriteAnimation(scene, handle), "pause succeeds");
    kaira::runtime::updateSpriteAnimations(scene, 1.0, &signals);
    check(scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle).currentFrame == 0, "paused animation does not advance");

    // switch to run [2..5] at 10 FPS (0.1s/frame) and jump 2 frames
    check(kaira::runtime::playSpriteAnimation(scene, handle, "run"), "play run succeeds");
    check(scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle).currentFrame == 2, "run starts at frame 2");
    kaira::runtime::updateSpriteAnimations(scene, 0.21, &signals);
    check(scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle).currentFrame == 4, "multi-frame dt jump advances to frame 4");

    // stop resets to startFrame
    check(kaira::runtime::stopSpriteAnimation(scene, handle), "stop succeeds");
    const auto &stoppedAnim = scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle);
    check(!stoppedAnim.playing && stoppedAnim.currentFrame == 2, "stop resets clip to startFrame");

    // unknown clip fails cleanly
    check(!kaira::runtime::playSpriteAnimation(scene, handle, "nonexistent"), "unknown clip returns false");

    // manual frame jump
    check(kaira::runtime::setSpriteAnimationFrame(scene, handle, 6), "set frame succeeds");
    check(approxEqual(scene.registry().get<kaira::runtime::SpriteComponent>(handle).uvMin.x, 0.5f), "manual frame updated sprite UV");
}

void testOneShotFinishedSignal()
{
    kaira::shared::EntityId heroId = kaira::shared::kInvalidEntityId;
    kaira::runtime::RuntimeScene scene = makeTestScene(heroId);
    const entt::entity handle = scene.findEntity(heroId);
    kaira::runtime::SignalDispatcher signals;

    std::vector<std::string> finishedClips;
    signals.connect(heroId, "animation_finished", [&](std::span<const kaira::runtime::SignalArg> args) {
        if (!args.empty()) {
            if (const auto *name = std::get_if<std::string>(&args[0])) {
                finishedClips.push_back(*name);
            }
        }
    });

    check(kaira::runtime::playSpriteAnimation(scene, handle, "attack"), "play attack succeeds");
    // attack is frames [6..7] at 10 FPS (0.1s/frame), non-looping
    kaira::runtime::updateSpriteAnimations(scene, 0.5, &signals);
    const auto &anim = scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle);
    check(!anim.playing && anim.currentFrame == 7, "one-shot clamped at endFrame and stopped");
    check(finishedClips.size() == 1 && finishedClips[0] == "attack", "animation_finished emitted once with clip name");

    // further updates do not re-emit
    kaira::runtime::updateSpriteAnimations(scene, 0.5, &signals);
    check(finishedClips.size() == 1, "animation_finished not duplicated");

    // replaying a finished one-shot restarts from startFrame
    check(kaira::runtime::playSpriteAnimation(scene, handle, "attack"), "replay finished one-shot");
    check(scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle).currentFrame == 6, "replayed one-shot reset to frame 6");
}

void testEdgeCases()
{
    kaira::shared::Scene sharedScene;
    auto &noSprite = sharedScene.createEntity("NoSprite");
    kaira::shared::AnimatedSprite2DComponent anim;
    anim.columns = 0;
    anim.rows = -1;
    anim.defaultClip = "still";
    anim.autoplay = true;
    anim.clips.push_back({"still", 0, 2, 0.0f, false});
    noSprite.setComponent(anim);

    kaira::runtime::RuntimeScene scene;
    check(scene.instantiate(sharedScene), "instantiate edge case scene");
    const entt::entity handle = scene.findEntity(noSprite.id);

    // missing SpriteComponent and zero FPS should not crash
    kaira::runtime::initializeSpriteAnimations(scene);
    kaira::runtime::updateSpriteAnimations(scene, 0.5, nullptr);
    check(scene.registry().get<kaira::runtime::AnimatedSprite2DComponent>(handle).currentFrame == 0, "zero FPS does not advance");
}

void testAtlasSubRegionUvMapping()
{
    const kaira::shared::SpriteAtlasRegion region{64.0f, 32.0f, 128.0f, 64.0f};
    const std::uint32_t texW = 256;
    const std::uint32_t texH = 256;

    // static atlas sprite maps full [0, 1] UVs to the region bounds
    const auto fullRect = kaira::runtime::resolveSpriteUvRect({0.0f, 0.0f}, {1.0f, 1.0f}, true, region, texW, texH);
    check(approxEqual(fullRect.uvMin.x, 0.25f) && approxEqual(fullRect.uvMin.y, 0.125f), "atlas static uvMin");
    check(approxEqual(fullRect.uvMax.x, 0.75f) && approxEqual(fullRect.uvMax.y, 0.375f), "atlas static uvMax");

    // animated frame inside a 4x2 grid subdivides the atlas region instead of the full texture
    const auto frameUv = kaira::runtime::computeSheetFrameUv(5, 4, 2);
    const auto animRect = kaira::runtime::resolveSpriteUvRect(frameUv.uvMin, frameUv.uvMax, true, region, texW, texH);
    check(approxEqual(animRect.uvMin.x, 0.375f) && approxEqual(animRect.uvMin.y, 0.25f), "atlas animated frame 5 uvMin");
    check(approxEqual(animRect.uvMax.x, 0.5f) && approxEqual(animRect.uvMax.y, 0.375f), "atlas animated frame 5 uvMax");

    // disabled atlas mode passes local frame UVs through unchanged
    const auto passthrough = kaira::runtime::resolveSpriteUvRect(frameUv.uvMin, frameUv.uvMax, false, region, texW, texH);
    check(approxEqual(passthrough.uvMin.x, frameUv.uvMin.x) && approxEqual(passthrough.uvMax.y, frameUv.uvMax.y), "non-atlas passthrough");

    // zero texture dimensions fall back safely
    const auto zeroTex = kaira::runtime::resolveSpriteUvRect(frameUv.uvMin, frameUv.uvMax, true, region, 0, texH);
    check(approxEqual(zeroTex.uvMin.x, frameUv.uvMin.x) && approxEqual(zeroTex.uvMax.y, frameUv.uvMax.y), "zero texture fallback");
}

} // namespace

int main()
{
    testGridUvComputation();
    testAutoplayLoopingAndControls();
    testOneShotFinishedSignal();
    testEdgeCases();
    testAtlasSubRegionUvMapping();
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
