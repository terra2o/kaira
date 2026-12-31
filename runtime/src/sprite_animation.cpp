// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/sprite_animation.hpp"

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>

namespace kaira::runtime
{

namespace
{

const shared::SpriteAnimationClip *findClip(const AnimatedSprite2DComponent &anim, std::string_view clipName)
{
    for (const auto &clip : anim.clips) {
        if (clip.name == clipName) {
            return &clip;
        }
    }
    return nullptr;
}

int clampFrameToGrid(int frameIndex, int columns, int rows)
{
    const int safeCols = std::max(1, columns);
    const int safeRows = std::max(1, rows);
    const int maxFrame = safeCols * safeRows - 1;
    return std::clamp(frameIndex, 0, maxFrame);
}

void applyFrameUv(entt::registry &registry, entt::entity entity, const AnimatedSprite2DComponent &anim, int frameIndex)
{
    auto *sprite = registry.try_get<SpriteComponent>(entity);
    if (sprite == nullptr) {
        return;
    }
    const SpriteSheetUvRect rect = computeSheetFrameUv(frameIndex, anim.columns, anim.rows);
    sprite->uvMin = rect.uvMin;
    sprite->uvMax = rect.uvMax;
}

void emitFinishedSignal(entt::registry &registry, entt::entity entity, SignalDispatcher *signals, const std::string &clipName)
{
    if (signals == nullptr) {
        return;
    }
    const auto *idComp = registry.try_get<IdComponent>(entity);
    if (idComp == nullptr) {
        return;
    }
    const SignalArg arg = clipName;
    signals->emitSignal(idComp->id, "animation_finished", std::span<const SignalArg>(&arg, 1));
}

void advanceClip(entt::registry &registry,
                 entt::entity entity,
                 AnimatedSprite2DComponent &anim,
                 const shared::SpriteAnimationClip &clip,
                 double deltaTime,
                 SignalDispatcher *signals)
{
    if (clip.fps <= 0.0f) {
        return;
    }

    const int start = clampFrameToGrid(clip.startFrame, anim.columns, anim.rows);
    const int end = std::max(start, clampFrameToGrid(clip.endFrame, anim.columns, anim.rows));
    const int frameCount = end - start + 1;
    if (frameCount <= 0) {
        return;
    }

    const double frameDuration = 1.0 / static_cast<double>(clip.fps);
    anim.frameAccumulator += deltaTime;
    if (anim.frameAccumulator < frameDuration) {
        return;
    }

    const int steps = static_cast<int>(std::floor(anim.frameAccumulator / frameDuration));
    anim.frameAccumulator -= static_cast<double>(steps) * frameDuration;

    const int relativeFrame = std::clamp(anim.currentFrame, start, end) - start;
    const int nextRelative = relativeFrame + steps;

    if (clip.loop) {
        anim.currentFrame = start + (nextRelative % frameCount);
        applyFrameUv(registry, entity, anim, anim.currentFrame);
        return;
    }

    if (nextRelative >= frameCount - 1) {
        anim.currentFrame = end;
        anim.frameAccumulator = 0.0;
        anim.playing = false;
        applyFrameUv(registry, entity, anim, anim.currentFrame);
        if (!anim.finishedEmitted) {
            anim.finishedEmitted = true;
            emitFinishedSignal(registry, entity, signals, clip.name);
        }
        return;
    }

    anim.currentFrame = start + nextRelative;
    applyFrameUv(registry, entity, anim, anim.currentFrame);
}

} // namespace

SpriteSheetUvRect computeSheetFrameUv(int frameIndex, int columns, int rows)
{
    const int safeCols = std::max(1, columns);
    const int safeRows = std::max(1, rows);
    const int clamped = clampFrameToGrid(frameIndex, safeCols, safeRows);
    const int col = clamped % safeCols;
    const int row = clamped / safeCols;
    const float invCols = 1.0f / static_cast<float>(safeCols);
    const float invRows = 1.0f / static_cast<float>(safeRows);
    return {
        {static_cast<float>(col) * invCols, static_cast<float>(row) * invRows},
        {static_cast<float>(col + 1) * invCols, static_cast<float>(row + 1) * invRows},
    };
}

SpriteSheetUvRect resolveSpriteUvRect(shared::Vec2 localUvMin,
                                      shared::Vec2 localUvMax,
                                      bool useAtlas,
                                      const shared::SpriteAtlasRegion &atlasRegion,
                                      std::uint32_t textureWidth,
                                      std::uint32_t textureHeight)
{
    if (!useAtlas || atlasRegion.width <= 0.0f || atlasRegion.height <= 0.0f || textureWidth == 0 || textureHeight == 0) {
        return {localUvMin, localUvMax};
    }

    const float invW = 1.0f / static_cast<float>(textureWidth);
    const float invH = 1.0f / static_cast<float>(textureHeight);
    const float atlasMinU = std::clamp(atlasRegion.x * invW, 0.0f, 1.0f);
    const float atlasMinV = std::clamp(atlasRegion.y * invH, 0.0f, 1.0f);
    const float atlasMaxU = std::clamp((atlasRegion.x + atlasRegion.width) * invW, 0.0f, 1.0f);
    const float atlasMaxV = std::clamp((atlasRegion.y + atlasRegion.height) * invH, 0.0f, 1.0f);
    const float spanU = atlasMaxU - atlasMinU;
    const float spanV = atlasMaxV - atlasMinV;

    return {
        {atlasMinU + localUvMin.x * spanU, atlasMinV + localUvMin.y * spanV},
        {atlasMinU + localUvMax.x * spanU, atlasMinV + localUvMax.y * spanV},
    };
}

bool playSpriteAnimation(RuntimeScene &scene, entt::entity entity, std::string_view clipName, bool restart)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *anim = registry.try_get<AnimatedSprite2DComponent>(entity);
    if (anim == nullptr) {
        return false;
    }
    const auto *clip = findClip(*anim, clipName);
    if (clip == nullptr) {
        return false;
    }

    const bool sameClip = (anim->currentClip == clipName);
    if (!sameClip || restart) {
        anim->currentClip = clip->name;
        anim->currentFrame = clampFrameToGrid(clip->startFrame, anim->columns, anim->rows);
        anim->frameAccumulator = 0.0;
        anim->finishedEmitted = false;
    } else if (!clip->loop && anim->finishedEmitted) {
        // resume from start when re-playing a finished one-shot clip
        anim->currentFrame = clampFrameToGrid(clip->startFrame, anim->columns, anim->rows);
        anim->frameAccumulator = 0.0;
        anim->finishedEmitted = false;
    }

    anim->playing = true;
    applyFrameUv(registry, entity, *anim, anim->currentFrame);
    return true;
}

bool pauseSpriteAnimation(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *anim = registry.try_get<AnimatedSprite2DComponent>(entity);
    if (anim == nullptr) {
        return false;
    }
    anim->playing = false;
    return true;
}

bool stopSpriteAnimation(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *anim = registry.try_get<AnimatedSprite2DComponent>(entity);
    if (anim == nullptr) {
        return false;
    }
    anim->playing = false;
    anim->frameAccumulator = 0.0;
    anim->finishedEmitted = false;
    if (const auto *clip = findClip(*anim, anim->currentClip)) {
        anim->currentFrame = clampFrameToGrid(clip->startFrame, anim->columns, anim->rows);
    } else {
        anim->currentFrame = clampFrameToGrid(0, anim->columns, anim->rows);
    }
    applyFrameUv(registry, entity, *anim, anim->currentFrame);
    return true;
}

bool setSpriteAnimationFrame(RuntimeScene &scene, entt::entity entity, int frameIndex)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *anim = registry.try_get<AnimatedSprite2DComponent>(entity);
    if (anim == nullptr) {
        return false;
    }
    anim->currentFrame = clampFrameToGrid(frameIndex, anim->columns, anim->rows);
    anim->frameAccumulator = 0.0;
    applyFrameUv(registry, entity, *anim, anim->currentFrame);
    return true;
}

void initializeSpriteAnimations(RuntimeScene &scene)
{
    auto &registry = scene.registry();
    auto view = registry.view<AnimatedSprite2DComponent>();
    for (const entt::entity entity : view) {
        auto &anim = view.get<AnimatedSprite2DComponent>(entity);
        anim.playing = false;
        anim.frameAccumulator = 0.0;
        anim.finishedEmitted = false;
        if (anim.autoplay && !anim.defaultClip.empty()) {
            playSpriteAnimation(scene, entity, anim.defaultClip, true);
            continue;
        }
        anim.currentFrame = clampFrameToGrid(anim.currentFrame, anim.columns, anim.rows);
        applyFrameUv(registry, entity, anim, anim.currentFrame);
    }
}

void updateSpriteAnimations(RuntimeScene &scene, double deltaTime, SignalDispatcher *signals)
{
    if (deltaTime <= 0.0) {
        return;
    }

    auto &registry = scene.registry();
    auto view = registry.view<AnimatedSprite2DComponent>();
    // snapshot entities so signal callbacks mutating the registry do not invalidate iteration
    std::vector<entt::entity> entities(view.begin(), view.end());
    for (const entt::entity entity : entities) {
        if (!registry.valid(entity)) {
            continue;
        }
        auto *anim = registry.try_get<AnimatedSprite2DComponent>(entity);
        if (anim == nullptr || !anim->playing || anim->currentClip.empty()) {
            continue;
        }
        const auto *clip = findClip(*anim, anim->currentClip);
        if (clip == nullptr) {
            anim->playing = false;
            continue;
        }
        advanceClip(registry, entity, *anim, *clip, deltaTime, signals);
    }
}

} // namespace kaira::runtime
