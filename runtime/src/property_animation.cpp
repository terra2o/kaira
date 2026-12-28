// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/property_animation.hpp"

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace kaira::runtime
{

namespace
{

const shared::PropertyAnimationClip *findClip(const AnimationPlayerComponent &player, std::string_view clipName)
{
    for (const auto &clip : player.clips) {
        if (clip.name == clipName) {
            return &clip;
        }
    }
    return nullptr;
}

shared::OverrideValue interpolateValue(const shared::OverrideValue &a, const shared::OverrideValue &b, float t)
{
    if (a.index() != b.index()) {
        return a;
    }

    if (const auto *fa = std::get_if<float>(&a)) {
        const float fb = std::get<float>(b);
        return *fa + (fb - *fa) * t;
    }
    if (const auto *v2a = std::get_if<shared::Vec2>(&a)) {
        const auto &v2b = std::get<shared::Vec2>(b);
        return shared::Vec2{
            v2a->x + (v2b.x - v2a->x) * t,
            v2a->y + (v2b.y - v2a->y) * t,
        };
    }
    if (const auto *v4a = std::get_if<shared::Vec4>(&a)) {
        const auto &v4b = std::get<shared::Vec4>(b);
        return shared::Vec4{
            v4a->x + (v4b.x - v4a->x) * t,
            v4a->y + (v4b.y - v4a->y) * t,
            v4a->z + (v4b.z - v4a->z) * t,
            v4a->w + (v4b.w - v4a->w) * t,
        };
    }
    return a;
}

void setScriptPropertyOverride(ScriptComponent &script, std::string_view propName, const shared::OverrideValue &value)
{
    for (auto &existing : script.properties) {
        if (existing.name == propName) {
            existing.value = value;
            return;
        }
    }
    script.properties.push_back(shared::ScriptProperty{std::string(propName), value});
}

bool applyTrackValue(RuntimeScene &scene,
                     entt::entity owner,
                     const shared::PropertyAnimationTrack &track,
                     const shared::OverrideValue &value,
                     ScriptEngine *scripts)
{
    auto &registry = scene.registry();
    const entt::entity target = (track.targetEntityId == shared::kInvalidEntityId) ? owner : scene.findEntity(track.targetEntityId);
    if (target == entt::null || !registry.valid(target)) {
        return false;
    }

    const std::string &path = track.propertyPath;
    if (path == "pos") {
        if (const auto *v = std::get_if<shared::Vec2>(&value)) {
            if (auto *transform = registry.try_get<TransformComponent>(target)) {
                transform->local.position = *v;
                return true;
            }
        }
        return false;
    }
    if (path == "rot") {
        if (const auto *v = std::get_if<float>(&value)) {
            if (auto *transform = registry.try_get<TransformComponent>(target)) {
                transform->local.rotation = *v;
                return true;
            }
        }
        return false;
    }
    if (path == "scale") {
        if (const auto *v = std::get_if<shared::Vec2>(&value)) {
            if (auto *transform = registry.try_get<TransformComponent>(target)) {
                transform->local.scale = *v;
                return true;
            }
        }
        return false;
    }
    if (path == "sprite.color") {
        if (const auto *v = std::get_if<shared::Vec4>(&value)) {
            if (auto *sprite = registry.try_get<SpriteComponent>(target)) {
                sprite->color = *v;
            }
        }
        return false;
    }
    if (path == "sprite.visible") {
        if (const auto *v = std::get_if<bool>(&value)) {
            if (auto *sprite = registry.try_get<SpriteComponent>(target)) {
                sprite->visible = *v;
            }
        }
        return false;
    }
    if (path.starts_with("script.")) {
        const std::string_view propName = std::string_view(path).substr(7);
        if (propName.empty()) {
            return false;
        }
        if (auto *script = registry.try_get<ScriptComponent>(target)) {
            setScriptPropertyOverride(*script, propName, value);
        }
        if (scripts != nullptr) {
            scripts->setEntityProperty(target, propName, value);
        }
    }
    return false;
}

void applyClipAtTime(RuntimeScene &scene, entt::entity owner, const shared::PropertyAnimationClip &clip, double time, ScriptEngine *scripts)
{
    bool transformChanged = false;
    for (const auto &track : clip.tracks) {
        const auto value = evaluatePropertyTrack(track, time);
        if (value.has_value()) {
            transformChanged |= applyTrackValue(scene, owner, track, *value, scripts);
        }
    }
    if (transformChanged) {
        scene.updateWorldTransforms();
    }
}

void emitFinishedSignal(entt::registry &registry, entt::entity entity, SignalDispatcher *signalDispatcher, const std::string &clipName)
{
    if (signalDispatcher == nullptr) {
        return;
    }
    const auto *idComp = registry.try_get<IdComponent>(entity);
    if (idComp == nullptr) {
        return;
    }
    const SignalArg arg = clipName;
    signalDispatcher->emitSignal(idComp->id, "property_animation_finished", std::span<const SignalArg>(&arg, 1));
}

} // namespace

std::optional<shared::OverrideValue> evaluatePropertyTrack(const shared::PropertyAnimationTrack &track, double time)
{
    if (track.keyframes.empty()) {
        return std::nullopt;
    }
    if (track.keyframes.size() == 1 || time <= static_cast<double>(track.keyframes.front().time)) {
        return track.keyframes.front().value;
    }
    if (time >= static_cast<double>(track.keyframes.back().time)) {
        return track.keyframes.back().value;
    }

    for (std::size_t i = 0; i + 1 < track.keyframes.size(); ++i) {
        const auto &a = track.keyframes[i];
        const auto &b = track.keyframes[i + 1];
        const double tA = static_cast<double>(a.time);
        const double tB = static_cast<double>(b.time);
        if (time < tA || time > tB) {
            continue;
        }
        if (track.interpolation == shared::PropertyAnimationInterpolation::Step || tB <= tA) {
            return a.value;
        }
        const float factor = static_cast<float>((time - tA) / (tB - tA));
        return interpolateValue(a.value, b.value, factor);
    }

    return track.keyframes.back().value;
}

bool playPropertyAnimation(RuntimeScene &scene, entt::entity entity, std::string_view clipName, bool restart, ScriptEngine *scripts)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *player = registry.try_get<AnimationPlayerComponent>(entity);
    if (player == nullptr) {
        return false;
    }
    const auto *clip = findClip(*player, clipName);
    if (clip == nullptr) {
        return false;
    }

    const bool sameClip = (player->currentClip == clipName);
    if (!sameClip || restart) {
        player->currentClip = clip->name;
        player->currentTime = 0.0;
        player->finishedEmitted = false;
    } else if (!clip->loop && player->finishedEmitted) {
        // rewind when replaying a finished one-shot clip
        player->currentTime = 0.0;
        player->finishedEmitted = false;
    }

    player->playing = true;
    applyClipAtTime(scene, entity, *clip, player->currentTime, scripts);
    return true;
}

bool pausePropertyAnimation(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *player = registry.try_get<AnimationPlayerComponent>(entity);
    if (player == nullptr) {
        return false;
    }
    player->playing = false;
    return true;
}

bool stopPropertyAnimation(RuntimeScene &scene, entt::entity entity, ScriptEngine *scripts)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *player = registry.try_get<AnimationPlayerComponent>(entity);
    if (player == nullptr) {
        return false;
    }
    player->playing = false;
    player->currentTime = 0.0;
    player->finishedEmitted = false;
    if (const auto *clip = findClip(*player, player->currentClip)) {
        applyClipAtTime(scene, entity, *clip, 0.0, scripts);
    }
    return true;
}

bool seekPropertyAnimation(RuntimeScene &scene, entt::entity entity, double time, ScriptEngine *scripts)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }
    auto *player = registry.try_get<AnimationPlayerComponent>(entity);
    if (player == nullptr) {
        return false;
    }
    const auto *clip = findClip(*player, player->currentClip);
    if (clip == nullptr) {
        return false;
    }

    const double maxTime = std::max(0.0, static_cast<double>(clip->duration));
    player->currentTime = std::clamp(time, 0.0, maxTime);
    if (player->currentTime < maxTime) {
        player->finishedEmitted = false;
    }
    applyClipAtTime(scene, entity, *clip, player->currentTime, scripts);
    return true;
}

void initializePropertyAnimations(RuntimeScene &scene, ScriptEngine *scripts)
{
    auto &registry = scene.registry();
    auto view = registry.view<AnimationPlayerComponent>();
    for (const entt::entity entity : view) {
        auto &player = view.get<AnimationPlayerComponent>(entity);
        player.playing = false;
        player.currentTime = 0.0;
        player.finishedEmitted = false;
        if (player.autoplay && !player.defaultClip.empty()) {
            playPropertyAnimation(scene, entity, player.defaultClip, true, scripts);
        }
    }
}

void updatePropertyAnimations(RuntimeScene &scene, double deltaTime, ScriptEngine *scripts, SignalDispatcher *signalDispatcher)
{
    if (deltaTime <= 0.0) {
        return;
    }

    auto &registry = scene.registry();
    auto view = registry.view<AnimationPlayerComponent>();
    // snapshot entities so signal callbacks mutating the registry do not invalidate iteration
    std::vector<entt::entity> entities(view.begin(), view.end());
    for (const entt::entity entity : entities) {
        if (!registry.valid(entity)) {
            continue;
        }
        auto *player = registry.try_get<AnimationPlayerComponent>(entity);
        if (player == nullptr || !player->playing || player->currentClip.empty()) {
            continue;
        }
        const auto *clip = findClip(*player, player->currentClip);
        if (clip == nullptr) {
            player->playing = false;
            continue;
        }

        const double effectiveSpeed = static_cast<double>(clip->speed) * static_cast<double>(player->speedScale);
        if (effectiveSpeed <= 0.0) {
            continue;
        }

        const double duration = std::max(0.0, static_cast<double>(clip->duration));
        player->currentTime += deltaTime * effectiveSpeed;

        if (duration <= 0.0) {
            player->currentTime = 0.0;
            applyClipAtTime(scene, entity, *clip, 0.0, scripts);
            if (!clip->loop) {
                player->playing = false;
                if (!player->finishedEmitted) {
                    player->finishedEmitted = true;
                    emitFinishedSignal(registry, entity, signalDispatcher, clip->name);
                }
            }
            continue;
        }

        if (clip->loop) {
            player->currentTime = std::fmod(player->currentTime, duration);
            applyClipAtTime(scene, entity, *clip, player->currentTime, scripts);
            continue;
        }

        if (player->currentTime >= duration) {
            player->currentTime = duration;
            player->playing = false;
            applyClipAtTime(scene, entity, *clip, player->currentTime, scripts);
            if (!player->finishedEmitted) {
                player->finishedEmitted = true;
                emitFinishedSignal(registry, entity, signalDispatcher, clip->name);
            }
            continue;
        }

        applyClipAtTime(scene, entity, *clip, player->currentTime, scripts);
    }
}

} // namespace kaira::runtime
