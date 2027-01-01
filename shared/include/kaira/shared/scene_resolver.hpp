// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/components.hpp>
#include <kaira/shared/scene.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kaira::shared
{

/// callback used by `resolveScene` to load a referenced `.kscene` file
using SceneLoadCallback = std::function<SceneIoResult(const std::string &scenePath, Scene &outScene)>;

/// tracks where an expanded entity originated inside a nested scene tree
struct EntityProvenance {
    EntityId instanceRootId = kInvalidEntityId; ///< owning entity with `SceneInstanceComponent` in the root scene
    std::string sourceScenePath; ///< scene path that directly defines this entity
    std::vector<EntityId> localPath; ///< chain of local entity ids relative to `instanceRootId`
};

/// flattened scene paired with provenance metadata for each instanced entity
struct ResolvedScene {
    Scene scene; ///< expanded flat scene ready for runtime or viewport use
    std::unordered_map<EntityId, EntityProvenance> provenance; ///< provenance indexed by resolved `EntityId`
};

/// outcome of resolving nested scene instances
struct SceneResolveResult {
    bool ok = false; ///< true when all referenced scenes loaded without cycles
    std::string error; ///< human-readable error message when `ok` is false
    ResolvedScene resolved; ///< populated when `ok` is true
};

namespace detail
{

inline bool applyPropertyOverride(Entity &entity, const PropertyOverride &prop)
{
    const std::string &key = prop.property;

    if (key == "name") {
        if (const auto *v = std::get_if<std::string>(&prop.value)) {
            entity.name = *v;
            return true;
        }
        return false;
    }
    if (key == "pos") {
        if (const auto *v = std::get_if<Vec2>(&prop.value)) {
            entity.transform.position = *v;
            return true;
        }
        return false;
    }
    if (key == "rot") {
        if (const auto *v = std::get_if<float>(&prop.value)) {
            entity.transform.rotation = *v;
            return true;
        }
        return false;
    }
    if (key == "scale") {
        if (const auto *v = std::get_if<Vec2>(&prop.value)) {
            entity.transform.scale = *v;
            return true;
        }
        return false;
    }

    if (auto *sprite = entity.getComponent<SpriteComponent>()) {
        if (key == "sprite.texturePath") {
            if (const auto *v = std::get_if<std::string>(&prop.value)) {
                sprite->texturePath = *v;
                return true;
            }
        } else if (key == "sprite.color") {
            if (const auto *v = std::get_if<Vec4>(&prop.value)) {
                sprite->color = *v;
                return true;
            }
        } else if (key == "sprite.size") {
            if (const auto *v = std::get_if<Vec2>(&prop.value)) {
                sprite->size = *v;
                return true;
            }
        } else if (key == "sprite.layer") {
            if (const auto *v = std::get_if<int>(&prop.value)) {
                sprite->layer = *v;
                return true;
            }
        } else if (key == "sprite.flipX") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                sprite->flipX = *v;
                return true;
            }
        } else if (key == "sprite.flipY") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                sprite->flipY = *v;
                return true;
            }
        } else if (key == "sprite.visible") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                sprite->visible = *v;
                return true;
            }
        } else if (key == "sprite.shaderPath") {
            if (const auto *v = std::get_if<std::string>(&prop.value)) {
                sprite->shaderPath = *v;
                return true;
            }
        } else if (key == "sprite.useAtlas") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                sprite->useAtlas = *v;
                return true;
            }
        } else if (key == "sprite.atlasRegion") {
            if (const auto *v = std::get_if<Vec4>(&prop.value)) {
                sprite->atlasRegion = {v->x, v->y, v->z, v->w};
                return true;
            }
        }
    }

    if (auto *anim = entity.getComponent<AnimatedSprite2DComponent>()) {
        if (key == "animated_sprite2d.columns") {
            if (const auto *v = std::get_if<int>(&prop.value); v && *v >= 1) {
                anim->columns = *v;
                return true;
            }
        } else if (key == "animated_sprite2d.rows") {
            if (const auto *v = std::get_if<int>(&prop.value); v && *v >= 1) {
                anim->rows = *v;
                return true;
            }
        } else if (key == "animated_sprite2d.defaultClip") {
            if (const auto *v = std::get_if<std::string>(&prop.value)) {
                anim->defaultClip = *v;
                return true;
            }
        } else if (key == "animated_sprite2d.autoplay") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                anim->autoplay = *v;
                return true;
            }
        }
    }

    if (auto *player = entity.getComponent<AnimationPlayerComponent>()) {
        if (key == "animation_player.defaultClip") {
            if (const auto *v = std::get_if<std::string>(&prop.value)) {
                player->defaultClip = *v;
                return true;
            }
        } else if (key == "animation_player.autoplay") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                player->autoplay = *v;
                return true;
            }
        }
    }

    if (auto *camera = entity.getComponent<Camera2DComponent>()) {
        if (key == "camera2d.zoom") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->zoom = *v;
                return true;
            }
        } else if (key == "camera2d.nearPlane") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->nearPlane = *v;
                return true;
            }
        } else if (key == "camera2d.farPlane") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->farPlane = *v;
                return true;
            }
        } else if (key == "camera2d.primary") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                camera->primary = *v;
                return true;
            }
        } else if (key == "camera2d.ignoreRotation") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                camera->ignoreRotation = *v;
                return true;
            }
        } else if (key == "camera2d.positionSmoothingEnabled") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                camera->positionSmoothingEnabled = *v;
                return true;
            }
        } else if (key == "camera2d.positionSmoothingSpeed") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->positionSmoothingSpeed = *v;
                return true;
            }
        } else if (key == "camera2d.followOffset") {
            if (const auto *v = std::get_if<Vec2>(&prop.value)) {
                camera->followOffset = *v;
                return true;
            }
        } else if (key == "camera2d.limitsEnabled") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                camera->limitsEnabled = *v;
                return true;
            }
        } else if (key == "camera2d.limitLeft") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->limitLeft = *v;
                return true;
            }
        } else if (key == "camera2d.limitRight") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->limitRight = *v;
                return true;
            }
        } else if (key == "camera2d.limitBottom") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->limitBottom = *v;
                return true;
            }
        } else if (key == "camera2d.limitTop") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->limitTop = *v;
                return true;
            }
        } else if (key == "camera2d.shakeMaxOffset") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->shakeMaxOffset = *v;
                return true;
            }
        } else if (key == "camera2d.shakeMaxRotation") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->shakeMaxRotation = *v;
                return true;
            }
        } else if (key == "camera2d.shakeDecay") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                camera->shakeDecay = *v;
                return true;
            }
        }
    }

    if (auto *collider = entity.getComponent<Collider2DComponent>()) {
        if (key == "collider2d.offset") {
            if (const auto *v = std::get_if<Vec2>(&prop.value)) {
                collider->offset = *v;
                return true;
            }
        } else if (key == "collider2d.size") {
            if (const auto *v = std::get_if<Vec2>(&prop.value)) {
                collider->size = *v;
                return true;
            }
        } else if (key == "collider2d.radius") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                collider->radius = *v;
                return true;
            }
        } else if (key == "collider2d.isTrigger") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                collider->isTrigger = *v;
                return true;
            }
        } else if (key == "collider2d.hasDebugColor") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                collider->hasDebugColor = *v;
                return true;
            }
        } else if (key == "collider2d.debugColor") {
            if (const auto *v = std::get_if<Vec4>(&prop.value)) {
                collider->debugColor = *v;
                return true;
            }
        }
    }

    if (auto *area = entity.getComponent<Area2DComponent>()) {
        if (key == "area2d.monitoring") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                area->monitoring = *v;
                return true;
            }
        } else if (key == "area2d.monitorable") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                area->monitorable = *v;
                return true;
            }
        }
    }

    if (auto *body = entity.getComponent<CharacterBody2DComponent>()) {
        if (key == "characterbody2d.upDirection") {
            if (const auto *v = std::get_if<Vec2>(&prop.value)) {
                body->upDirection = *v;
                return true;
            }
        } else if (key == "characterbody2d.floorMaxAngle") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->floorMaxAngle = *v;
                return true;
            }
        } else if (key == "characterbody2d.floorSnapLength") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->floorSnapLength = *v;
                return true;
            }
        } else if (key == "characterbody2d.floorStopOnSlope") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                body->floorStopOnSlope = *v;
                return true;
            }
        } else if (key == "characterbody2d.slideOnCeiling") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                body->slideOnCeiling = *v;
                return true;
            }
        } else if (key == "characterbody2d.wallMinSlideAngle") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->wallMinSlideAngle = *v;
                return true;
            }
        } else if (key == "characterbody2d.safeMargin") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->safeMargin = *v;
                return true;
            }
        }
    }

    if (auto *body = entity.getComponent<StaticBody2DComponent>()) {
        if (key == "staticbody2d.friction") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->friction = *v;
                return true;
            }
        } else if (key == "staticbody2d.restitution") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->restitution = *v;
                return true;
            }
        } else if (key == "staticbody2d.constantLinearVelocity") {
            if (const auto *v = std::get_if<Vec2>(&prop.value)) {
                body->constantLinearVelocity = *v;
                return true;
            }
        } else if (key == "staticbody2d.constantAngularVelocity") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->constantAngularVelocity = *v;
                return true;
            }
        }
    }

    if (auto *body = entity.getComponent<AnimatableBody2DComponent>()) {
        if (key == "animatablebody2d.friction") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->friction = *v;
                return true;
            }
        } else if (key == "animatablebody2d.restitution") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->restitution = *v;
                return true;
            }
        } else if (key == "animatablebody2d.syncToPhysics") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                body->syncToPhysics = *v;
                return true;
            }
        }
    }

    if (auto *body = entity.getComponent<RigidBody2DComponent>()) {
        if (key == "rigidbody2d.gravityScale") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->gravityScale = *v;
                return true;
            }
        } else if (key == "rigidbody2d.mass") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->mass = *v;
                return true;
            }
        } else if (key == "rigidbody2d.linearDamping") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->linearDamping = *v;
                return true;
            }
        } else if (key == "rigidbody2d.angularDamping") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->angularDamping = *v;
                return true;
            }
        } else if (key == "rigidbody2d.friction") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->friction = *v;
                return true;
            }
        } else if (key == "rigidbody2d.restitution") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->restitution = *v;
                return true;
            }
        } else if (key == "rigidbody2d.fixedRotation") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                body->fixedRotation = *v;
                return true;
            }
        } else if (key == "rigidbody2d.canSleep") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                body->canSleep = *v;
                return true;
            }
        } else if (key == "rigidbody2d.continuousCollision") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                body->continuousCollision = *v;
                return true;
            }
        } else if (key == "rigidbody2d.inertia") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                body->inertia = *v;
                return true;
            }
        }
    }

    if (auto *audio = entity.getComponent<AudioSourceComponent>()) {
        if (key == "audio_source.audioPath") {
            if (const auto *v = std::get_if<std::string>(&prop.value)) {
                audio->audioPath = *v;
                return true;
            }
        } else if (key == "audio_source.volume") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                audio->volume = *v;
                return true;
            }
        } else if (key == "audio_source.pitch") {
            if (const auto *v = std::get_if<float>(&prop.value)) {
                audio->pitch = *v;
                return true;
            }
        } else if (key == "audio_source.loop") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                audio->loop = *v;
                return true;
            }
        } else if (key == "audio_source.playOnStart") {
            if (const auto *v = std::get_if<bool>(&prop.value)) {
                audio->playOnStart = *v;
                return true;
            }
        }
    }

    if (auto *script = entity.getComponent<ScriptComponent>()) {
        if (key == "script.scriptPath") {
            if (const auto *v = std::get_if<std::string>(&prop.value)) {
                script->scriptPath = *v;
                return true;
            }
        } else if (key.starts_with("script.")) {
            const std::string propName = key.substr(7);
            if (!propName.empty()) {
                for (auto &existing : script->properties) {
                    if (existing.name == propName) {
                        existing.value = prop.value;
                        return true;
                    }
                }
                script->properties.push_back(ScriptProperty{propName, prop.value});
                return true;
            }
        }
    }

    return false;
}

inline SceneResolveResult expandSceneInstance(const SceneInstanceComponent &instance,
                                              EntityId parentResolvedId,
                                              EntityId topInstanceRootId,
                                              const std::vector<EntityId> &pathPrefix,
                                              const SceneLoadCallback &loader,
                                              std::vector<std::string> &activeStack,
                                              ResolvedScene &outResolved);

inline bool expandEntitiesInto(const Scene &sourceScene,
                               EntityId parentResolvedId,
                               EntityId topInstanceRootId,
                               const std::string &sourceScenePath,
                               const std::vector<EntityId> &pathPrefix,
                               const SceneLoadCallback &loader,
                               std::vector<std::string> &activeStack,
                               ResolvedScene &outResolved,
                               std::string &outError,
                               std::unordered_map<EntityId, EntityId> &outLocalToResolved)
{
    outLocalToResolved.clear();

    // allocate resolved ids first so parent links can be remapped regardless of order
    for (const auto &src : sourceScene.entities) {
        if (src.id == kInvalidEntityId) {
            continue;
        }
        Entity &created = outResolved.scene.createEntity(src.name, kInvalidEntityId);
        created.transform = src.transform;
        created.signalConnections = src.signalConnections;
        for (const auto &comp : src.components) {
            if (!std::holds_alternative<SceneInstanceComponent>(comp)) {
                created.components.push_back(comp);
            }
        }
        outLocalToResolved.emplace(src.id, created.id);

        EntityProvenance prov;
        prov.instanceRootId = topInstanceRootId;
        prov.sourceScenePath = sourceScenePath;
        prov.localPath = pathPrefix;
        prov.localPath.push_back(src.id);
        outResolved.provenance.emplace(created.id, std::move(prov));
    }

    for (const auto &src : sourceScene.entities) {
        const auto resolvedIt = outLocalToResolved.find(src.id);
        if (resolvedIt == outLocalToResolved.end()) {
            continue;
        }
        const EntityId resolvedId = resolvedIt->second;
        Entity *dst = outResolved.scene.findEntity(resolvedId);
        if (dst == nullptr) {
            continue;
        }

        if (src.parent == kInvalidEntityId) {
            dst->parent = parentResolvedId;
        } else {
            const auto parentIt = outLocalToResolved.find(src.parent);
            dst->parent = (parentIt != outLocalToResolved.end()) ? parentIt->second : parentResolvedId;
        }

        // remap signal connection targets inside the sub-scene and drop dangling links
        std::erase_if(dst->signalConnections, [&outLocalToResolved](SignalConnection &conn) {
            const auto targetIt = outLocalToResolved.find(conn.target);
            if (targetIt == outLocalToResolved.end()) {
                return true;
            }
            conn.target = targetIt->second;
            return false;
        });

        // remap non-zero property animation track targets inside the sub-scene and drop dangling tracks
        if (auto *player = dst->getComponent<AnimationPlayerComponent>()) {
            for (auto &clip : player->clips) {
                std::erase_if(clip.tracks, [&outLocalToResolved](PropertyAnimationTrack &track) {
                    if (track.targetEntityId == kInvalidEntityId) {
                        return false;
                    }
                    const auto targetIt = outLocalToResolved.find(track.targetEntityId);
                    if (targetIt == outLocalToResolved.end()) {
                        return true;
                    }
                    track.targetEntityId = targetIt->second;
                    return false;
                });
            }
        }
    }

    // recursively expand nested SceneInstanceComponents
    for (const auto &src : sourceScene.entities) {
        const auto *nested = src.getComponent<SceneInstanceComponent>();
        if (nested == nullptr) {
            continue;
        }
        const auto resolvedIt = outLocalToResolved.find(src.id);
        if (resolvedIt == outLocalToResolved.end()) {
            continue;
        }
        std::vector<EntityId> nestedPrefix = pathPrefix;
        nestedPrefix.push_back(src.id);

        const SceneResolveResult nestedResult =
            expandSceneInstance(*nested, resolvedIt->second, topInstanceRootId, nestedPrefix, loader, activeStack, outResolved);
        if (!nestedResult.ok) {
            outError = nestedResult.error;
            return false;
        }
    }

    return true;
}

inline bool removeComponentByTypeName(Entity &entity, std::string_view typeName)
{
    if (typeName == "sprite") {
        return entity.removeComponent<SpriteComponent>();
    }
    if (typeName == "animated_sprite2d") {
        return entity.removeComponent<AnimatedSprite2DComponent>();
    }
    if (typeName == "animation_player") {
        return entity.removeComponent<AnimationPlayerComponent>();
    }
    if (typeName == "camera2d") {
        return entity.removeComponent<Camera2DComponent>();
    }
    if (typeName == "collider2d") {
        return entity.removeComponent<Collider2DComponent>();
    }
    if (typeName == "area2d") {
        return entity.removeComponent<Area2DComponent>();
    }
    if (typeName == "static_body2d" || typeName == "staticbody2d") {
        return entity.removeComponent<StaticBody2DComponent>();
    }
    if (typeName == "animatable_body2d" || typeName == "animatablebody2d") {
        return entity.removeComponent<AnimatableBody2DComponent>();
    }
    if (typeName == "character_body2d" || typeName == "characterbody2d") {
        return entity.removeComponent<CharacterBody2DComponent>();
    }
    if (typeName == "rigid_body2d" || typeName == "rigidbody2d") {
        return entity.removeComponent<RigidBody2DComponent>();
    }
    if (typeName == "audio_source") {
        return entity.removeComponent<AudioSourceComponent>();
    }
    if (typeName == "script") {
        return entity.removeComponent<ScriptComponent>();
    }
    if (typeName == "tilemap") {
        return entity.removeComponent<TilemapComponent>();
    }
    if (typeName == "particle_emitter2d") {
        return entity.removeComponent<ParticleEmitter2DComponent>();
    }
    if (typeName == "point_light2d") {
        return entity.removeComponent<PointLight2DComponent>();
    }
    if (typeName == "directional_light2d") {
        return entity.removeComponent<DirectionalLight2DComponent>();
    }
    if (typeName == "light_occluder2d") {
        return entity.removeComponent<LightOccluder2DComponent>();
    }
    return false;
}

inline void setComponentFromData(Entity &entity, const OverrideComponentData &data)
{
    std::visit(
        [&entity](const auto &comp) {
            entity.setComponent(comp);
        },
        data);
}

inline void applyInstanceOverrides(const std::vector<EntityOverride> &overrides,
                                   EntityId topInstanceRootId,
                                   const std::vector<EntityId> &pathPrefix,
                                   ResolvedScene &resolved)
{
    for (const auto &entityOverride : overrides) {
        std::vector<EntityId> expectedPath = pathPrefix;
        expectedPath.insert(expectedPath.end(), entityOverride.targetPath.begin(), entityOverride.targetPath.end());

        for (const auto &[resolvedId, prov] : resolved.provenance) {
            if (prov.instanceRootId != topInstanceRootId || prov.localPath != expectedPath) {
                continue;
            }
            Entity *target = resolved.scene.findEntity(resolvedId);
            if (target == nullptr) {
                break;
            }
            for (const auto &typeName : entityOverride.removedComponents) {
                removeComponentByTypeName(*target, typeName);
            }
            for (const auto &comp : entityOverride.addedComponents) {
                setComponentFromData(*target, comp);
            }
            for (const auto &prop : entityOverride.properties) {
                applyPropertyOverride(*target, prop);
            }
            break;
        }
    }
}

inline SceneResolveResult expandSceneInstance(const SceneInstanceComponent &instance,
                                              EntityId parentResolvedId,
                                              EntityId topInstanceRootId,
                                              const std::vector<EntityId> &pathPrefix,
                                              const SceneLoadCallback &loader,
                                              std::vector<std::string> &activeStack,
                                              ResolvedScene &outResolved)
{
    if (instance.scenePath.empty()) {
        return {false, "scene_instance has empty scene path"};
    }
    if (std::find(activeStack.begin(), activeStack.end(), instance.scenePath) != activeStack.end()) {
        return {false, "circular scene reference detected: " + instance.scenePath};
    }

    Scene childScene;
    const SceneIoResult loadResult = loader(instance.scenePath, childScene);
    if (!loadResult.ok) {
        return {false, "failed to load instanced scene '" + instance.scenePath + "': " + loadResult.error};
    }

    activeStack.push_back(instance.scenePath);
    std::string error;
    std::unordered_map<EntityId, EntityId> localToResolved;
    const bool expanded = expandEntitiesInto(childScene,
                                             parentResolvedId,
                                             topInstanceRootId,
                                             instance.scenePath,
                                             pathPrefix,
                                             loader,
                                             activeStack,
                                             outResolved,
                                             error,
                                             localToResolved);
    activeStack.pop_back();

    if (!expanded) {
        return {false, error};
    }

    // apply this instance's overrides after child instances have expanded so outer overrides win
    applyInstanceOverrides(instance.overrides, topInstanceRootId, pathPrefix, outResolved);
    return {true, {}};
}

} // namespace detail

/// applies a single property override to `entity`; returns true when the property key and value type match
inline bool applyPropertyOverride(Entity &entity, const PropertyOverride &prop)
{
    return detail::applyPropertyOverride(entity, prop);
}

/// removes a component matching `typeName` (snake_case) from `entity`; returns true when removed
inline bool removeComponentByTypeName(Entity &entity, std::string_view typeName)
{
    return detail::removeComponentByTypeName(entity, typeName);
}

/// attaches or replaces the component stored in `data` on `entity`
inline void setComponentFromData(Entity &entity, const OverrideComponentData &data)
{
    detail::setComponentFromData(entity, data);
}

/// expands all `SceneInstanceComponent` entities in `root` into a flat `ResolvedScene` with overrides applied
inline SceneResolveResult resolveScene(const Scene &root, const SceneLoadCallback &loader, const std::string &rootPath = {})
{
    SceneResolveResult result;
    result.resolved.scene = root;
    result.resolved.scene.syncNextId();

    std::vector<std::string> activeStack;
    if (!rootPath.empty()) {
        activeStack.push_back(rootPath);
    }

    for (const auto &entity : root.entities) {
        const auto *instance = entity.getComponent<SceneInstanceComponent>();
        if (instance == nullptr) {
            continue;
        }
        const std::vector<EntityId> emptyPrefix;
        const SceneResolveResult expandResult = detail::expandSceneInstance(*instance, entity.id, entity.id, emptyPrefix, loader, activeStack, result.resolved);
        if (!expandResult.ok) {
            return {false, expandResult.error, {}};
        }
    }

    result.ok = true;
    return result;
}

} // namespace kaira::shared
