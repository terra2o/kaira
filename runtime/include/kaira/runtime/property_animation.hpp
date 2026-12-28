// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/components.hpp"

#include <entt.hpp>

#include <optional>
#include <string_view>

namespace kaira::runtime
{

class RuntimeScene;
class ScriptEngine;
class SignalDispatcher;

/// evaluates a property animation track at `time` seconds, returning `std::nullopt` for empty tracks
[[nodiscard]] std::optional<shared::OverrideValue> evaluatePropertyTrack(const shared::PropertyAnimationTrack &track, double time);

/// starts playing `clipName` on `entity`; returns false if the entity lacks the player component or clip
bool playPropertyAnimation(RuntimeScene &scene, entt::entity entity, std::string_view clipName, bool restart = false, ScriptEngine *scripts = nullptr);

/// pauses playback on `entity` while preserving the current clip and time
bool pausePropertyAnimation(RuntimeScene &scene, entt::entity entity);

/// stops playback on `entity` and resets playback time back to `0`
bool stopPropertyAnimation(RuntimeScene &scene, entt::entity entity, ScriptEngine *scripts = nullptr);

/// seeks `entity`'s active clip to `time` (clamped to `[0, duration]`) and applies all tracks at that time
bool seekPropertyAnimation(RuntimeScene &scene, entt::entity entity, double time, ScriptEngine *scripts = nullptr);

/// initializes all `AnimationPlayerComponent` instances in `scene`, starting `defaultClip` when `autoplay` is enabled
void initializePropertyAnimations(RuntimeScene &scene, ScriptEngine *scripts = nullptr);

/// advances all playing `AnimationPlayerComponent` instances by `deltaTime` seconds and emits `"property_animation_finished"` on one-shot completion
void updatePropertyAnimations(RuntimeScene &scene, double deltaTime, ScriptEngine *scripts = nullptr, SignalDispatcher *signalDispatcher = nullptr);

} // namespace kaira::runtime
