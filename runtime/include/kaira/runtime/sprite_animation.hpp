// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/components.hpp"
#include "kaira/shared/math.hpp"

#include <entt.hpp>

#include <cstdint>
#include <string_view>

namespace kaira::runtime
{

class RuntimeScene;
class SignalDispatcher;

/// normalized UV rectangle covering one cell of a sprite sheet
struct SpriteSheetUvRect {
    shared::Vec2 uvMin{0.0f, 0.0f}; ///< top-left normalized UV coordinate
    shared::Vec2 uvMax{1.0f, 1.0f}; ///< bottom-right normalized UV coordinate
};

/// computes the normalized UV rect for a 0-based row-major frame inside a `columns x rows` grid
[[nodiscard]] SpriteSheetUvRect computeSheetFrameUv(int frameIndex, int columns, int rows);

/// maps a local `[0, 1]` UV rect into the pixel-space `atlasRegion` of a texture when `useAtlas` is enabled
[[nodiscard]] SpriteSheetUvRect resolveSpriteUvRect(shared::Vec2 localUvMin,
                                                    shared::Vec2 localUvMax,
                                                    bool useAtlas,
                                                    const shared::SpriteAtlasRegion &atlasRegion,
                                                    std::uint32_t textureWidth,
                                                    std::uint32_t textureHeight);

/// starts playing `clipName` on `entity`; returns false if the entity lacks the animation component or clip
bool playSpriteAnimation(RuntimeScene &scene, entt::entity entity, std::string_view clipName, bool restart = false);

/// pauses playback on `entity` while preserving the current clip and frame
bool pauseSpriteAnimation(RuntimeScene &scene, entt::entity entity);

/// stops playback on `entity` and resets the current clip back to its `startFrame`
bool stopSpriteAnimation(RuntimeScene &scene, entt::entity entity);

/// jumps to `frameIndex` (clamped to the sprite sheet grid) and updates the sibling `SpriteComponent` UVs
bool setSpriteAnimationFrame(RuntimeScene &scene, entt::entity entity, int frameIndex);

/// initializes all `AnimatedSprite2DComponent` instances in `scene`, starting `defaultClip` when `autoplay` is enabled
void initializeSpriteAnimations(RuntimeScene &scene);

/// advances all playing `AnimatedSprite2DComponent` instances by `deltaTime` seconds and emits `"animation_finished"` on one-shot completion
void updateSpriteAnimations(RuntimeScene &scene, double deltaTime, SignalDispatcher *signals = nullptr);

} // namespace kaira::runtime
