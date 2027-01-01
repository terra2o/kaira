// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/resource_manager.hpp"

#include "kaira/runtime/camera2d_helpers.hpp"
#include "kaira/shared/scene.hpp"
#include "kaira/shared/scene_binary_serializer.hpp"
#include "kaira/shared/scene_resolver.hpp"
#include "kaira/shared/scene_serializer.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <queue>
#include <unordered_set>
#include <variant>

namespace kaira::runtime
{

namespace
{

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::SpriteComponent &sprite)
{
    registry.emplace_or_replace<SpriteComponent>(handle,
                                                 SpriteComponent{
                                                     sprite.texturePath,
                                                     sprite.color,
                                                     sprite.size,
                                                     sprite.layer,
                                                     sprite.flipX,
                                                     sprite.flipY,
                                                     sprite.visible,
                                                     {0.0f, 0.0f},
                                                     {1.0f, 1.0f},
                                                     sprite.shaderPath,
                                                     sprite.shaderParams,
                                                     sprite.useAtlas,
                                                     sprite.atlasRegion,
                                                 });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::AnimatedSprite2DComponent &anim)
{
    registry.emplace_or_replace<AnimatedSprite2DComponent>(handle,
                                                           AnimatedSprite2DComponent{
                                                               anim.columns,
                                                               anim.rows,
                                                               anim.defaultClip,
                                                               anim.autoplay,
                                                               anim.clips,
                                                           });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::AnimationPlayerComponent &player)
{
    registry.emplace_or_replace<AnimationPlayerComponent>(handle,
                                                          AnimationPlayerComponent{
                                                              player.defaultClip,
                                                              player.autoplay,
                                                              player.clips,
                                                          });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::Camera2DComponent &camera)
{
    registry.emplace_or_replace<Camera2DComponent>(handle,
                                                   Camera2DComponent{
                                                       camera.zoom,
                                                       camera.nearPlane,
                                                       camera.farPlane,
                                                       camera.primary,
                                                       camera.ignoreRotation,
                                                       camera.positionSmoothingEnabled,
                                                       camera.positionSmoothingSpeed,
                                                       camera.followOffset,
                                                       camera.limitsEnabled,
                                                       camera.limitLeft,
                                                       camera.limitRight,
                                                       camera.limitBottom,
                                                       camera.limitTop,
                                                       camera.shakeMaxOffset,
                                                       camera.shakeMaxRotation,
                                                       camera.shakeDecay,
                                                       camera.followTarget,
                                                   });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::Collider2DComponent &collider)
{
    registry.emplace_or_replace<Collider2DComponent>(handle,
                                                     Collider2DComponent{
                                                         collider.shape,
                                                         collider.offset,
                                                         collider.size,
                                                         collider.radius,
                                                         collider.isTrigger,
                                                         collider.hasDebugColor,
                                                         collider.debugColor,
                                                     });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::Area2DComponent &area)
{
    registry.emplace_or_replace<Area2DComponent>(handle,
                                                 Area2DComponent{
                                                     area.monitoring,
                                                     area.monitorable,
                                                     area.collisionLayer,
                                                     area.collisionMask,
                                                 });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::CharacterBody2DComponent &body)
{
    registry.emplace_or_replace<CharacterBody2DComponent>(handle,
                                                          CharacterBody2DComponent{
                                                              body.motionMode,
                                                              body.upDirection,
                                                              body.floorMaxAngle,
                                                              body.floorSnapLength,
                                                              body.floorStopOnSlope,
                                                              body.slideOnCeiling,
                                                              body.wallMinSlideAngle,
                                                              body.safeMargin,
                                                              body.collisionLayer,
                                                              body.collisionMask,
                                                          });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::StaticBody2DComponent &body)
{
    registry.emplace_or_replace<StaticBody2DComponent>(handle,
                                                       StaticBody2DComponent{
                                                           body.friction,
                                                           body.restitution,
                                                           body.constantLinearVelocity,
                                                           body.constantAngularVelocity,
                                                           body.collisionLayer,
                                                           body.collisionMask,
                                                       });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::AnimatableBody2DComponent &body)
{
    registry.emplace_or_replace<AnimatableBody2DComponent>(handle,
                                                           AnimatableBody2DComponent{
                                                               body.friction,
                                                               body.restitution,
                                                               body.syncToPhysics,
                                                               body.collisionLayer,
                                                               body.collisionMask,
                                                           });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::RigidBody2DComponent &body)
{
    registry.emplace_or_replace<RigidBody2DComponent>(handle,
                                                      RigidBody2DComponent{
                                                          body.gravityScale,
                                                          body.mass,
                                                          body.linearDamping,
                                                          body.angularDamping,
                                                          body.friction,
                                                          body.restitution,
                                                          body.fixedRotation,
                                                          body.canSleep,
                                                          body.continuousCollision,
                                                          body.inertia,
                                                          body.collisionLayer,
                                                          body.collisionMask,
                                                      });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::AudioSourceComponent &source)
{
    registry.emplace_or_replace<AudioSourceComponent>(handle,
                                                      AudioSourceComponent{
                                                          source.audioPath,
                                                          source.volume,
                                                          source.pitch,
                                                          source.loop,
                                                          source.playOnStart,
                                                      });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::ScriptComponent &script)
{
    registry.emplace_or_replace<ScriptComponent>(handle, ScriptComponent{script.scriptPath, script.properties});
}

void emplaceComponent(entt::registry &, entt::entity, const shared::SceneInstanceComponent &)
{
    // scene instances are expanded by shared::resolveScene before runtime instantiation
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::TilemapComponent &tilemap)
{
    registry.emplace_or_replace<TilemapComponent>(handle,
                                                  TilemapComponent{
                                                      tilemap.mapPath,
                                                      tilemap.pixelsPerUnit,
                                                      tilemap.baseLayer,
                                                      tilemap.generateCollision,
                                                      tilemap.visible,
                                                      tilemap.tint,
                                                      tilemap.textureFilter,
                                                  });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::ParticleEmitter2DComponent &emitter)
{
    ParticleEmitter2DComponent runtimeEmitter;
    runtimeEmitter.emitting = emitter.emitting;
    runtimeEmitter.oneShot = emitter.oneShot;
    runtimeEmitter.localSpace = emitter.localSpace;
    runtimeEmitter.maxParticles = emitter.maxParticles;
    runtimeEmitter.emissionRate = emitter.emissionRate;
    runtimeEmitter.burstCount = emitter.burstCount;
    runtimeEmitter.lifetimeMin = emitter.lifetimeMin;
    runtimeEmitter.lifetimeMax = emitter.lifetimeMax;
    runtimeEmitter.spawnOffset = emitter.spawnOffset;
    runtimeEmitter.spawnArea = emitter.spawnArea;
    runtimeEmitter.directionAngle = emitter.directionAngle;
    runtimeEmitter.spreadAngle = emitter.spreadAngle;
    runtimeEmitter.speedMin = emitter.speedMin;
    runtimeEmitter.speedMax = emitter.speedMax;
    runtimeEmitter.gravity = emitter.gravity;
    runtimeEmitter.damping = emitter.damping;
    runtimeEmitter.rotationMin = emitter.rotationMin;
    runtimeEmitter.rotationMax = emitter.rotationMax;
    runtimeEmitter.angularVelocityMin = emitter.angularVelocityMin;
    runtimeEmitter.angularVelocityMax = emitter.angularVelocityMax;
    runtimeEmitter.sizeStart = emitter.sizeStart;
    runtimeEmitter.sizeEnd = emitter.sizeEnd;
    runtimeEmitter.colorStart = emitter.colorStart;
    runtimeEmitter.colorEnd = emitter.colorEnd;
    runtimeEmitter.texturePath = emitter.texturePath;
    runtimeEmitter.layer = emitter.layer;
    runtimeEmitter.additive = emitter.additive;
    registry.emplace_or_replace<ParticleEmitter2DComponent>(handle, std::move(runtimeEmitter));
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::PointLight2DComponent &light)
{
    registry.emplace_or_replace<PointLight2DComponent>(handle,
                                                       PointLight2DComponent{
                                                           light.color,
                                                           light.intensity,
                                                           light.radius,
                                                           light.falloff,
                                                           light.castShadows,
                                                           light.enabled,
                                                       });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::DirectionalLight2DComponent &light)
{
    registry.emplace_or_replace<DirectionalLight2DComponent>(handle,
                                                             DirectionalLight2DComponent{
                                                                 light.color,
                                                                 light.intensity,
                                                                 light.enabled,
                                                             });
}

void emplaceComponent(entt::registry &registry, entt::entity handle, const shared::LightOccluder2DComponent &occluder)
{
    registry.emplace_or_replace<LightOccluder2DComponent>(handle,
                                                          LightOccluder2DComponent{
                                                              occluder.shape,
                                                              occluder.offset,
                                                              occluder.size,
                                                              occluder.radius,
                                                              occluder.polygon,
                                                              occluder.closed,
                                                              occluder.enabled,
                                                          });
}

bool hasParentCycle(entt::registry &registry,
                    entt::entity entity,
                    shared::EntityId entityId,
                    const std::unordered_map<shared::EntityId, entt::entity> &idToEntity)
{
    shared::EntityId current = registry.get<HierarchyComponent>(entity).parent;
    std::size_t remaining = idToEntity.size();

    while (current != shared::kInvalidEntityId && remaining > 0) {
        if (current == entityId) {
            return true;
        }
        const auto it = idToEntity.find(current);
        if (it == idToEntity.end()) {
            return false;
        }
        current = registry.get<HierarchyComponent>(it->second).parent;
        --remaining;
    }
    return false;
}

shared::SceneIoResult loadSceneFromPackedSource(const std::string &path, const ResourceManager &resources, shared::Scene &outScene)
{
    const std::string normalizedPath = normalizeAssetPath(path);
    const std::string cookedPath = shared::binaryScenePathFor(normalizedPath);
    if (!cookedPath.empty() && resources.assetExists(cookedPath)) {
        std::vector<std::uint8_t> cookedBytes;
        std::string readError;
        if (!resources.readAssetBytes(cookedPath, cookedBytes, &readError)) {
            return {false, readError};
        }
        return shared::loadSceneBinaryFromBytes(cookedBytes, outScene);
    }

    std::string sceneText;
    std::string readError;
    if (!resources.readAssetText(normalizedPath, sceneText, &readError)) {
        return {false, readError};
    }
    return shared::loadSceneFromString(sceneText, outScene);
}

} // namespace

bool RuntimeScene::loadResolvedFromFile(const std::string &path, shared::Scene &outScene, std::string *outError)
{
    shared::Scene loaded;
    const auto result = shared::loadScene(path, loaded);
    if (!result.ok) {
        if (outError != nullptr) {
            *outError = result.error;
        }
        return false;
    }

    const std::filesystem::path baseDir = std::filesystem::path(path).parent_path();
    const auto loader = [&baseDir](const std::string &scenePath, shared::Scene &childScene) -> shared::SceneIoResult {
        std::filesystem::path resolvedPath(scenePath);
        if (resolvedPath.is_relative()) {
            resolvedPath = baseDir / resolvedPath;
        }
        return shared::loadScene(resolvedPath.string(), childScene);
    };

    const auto resolveResult = shared::resolveScene(loaded, loader, path);
    if (!resolveResult.ok) {
        if (outError != nullptr) {
            *outError = resolveResult.error;
        }
        return false;
    }

    outScene = std::move(resolveResult.resolved.scene);
    return true;
}

bool RuntimeScene::loadResolvedFromSource(const std::string &path, const ResourceManager &resources, shared::Scene &outScene, std::string *outError)
{
    if (!resources.isPacked()) {
        return loadResolvedFromFile(resources.resolveAssetPath(path), outScene, outError);
    }

    shared::Scene loaded;
    const auto result = loadSceneFromPackedSource(path, resources, loaded);
    if (!result.ok) {
        if (outError != nullptr) {
            *outError = result.error;
        }
        return false;
    }

    const std::filesystem::path baseDir = std::filesystem::path(normalizeAssetPath(path)).parent_path();
    const auto loader = [&baseDir, &resources](const std::string &scenePath, shared::Scene &childScene) -> shared::SceneIoResult {
        std::filesystem::path resolvedPath(scenePath);
        if (resolvedPath.is_relative() && !baseDir.empty()) {
            resolvedPath = baseDir / resolvedPath;
        }
        return loadSceneFromPackedSource(resolvedPath.generic_string(), resources, childScene);
    };

    const auto resolveResult = shared::resolveScene(loaded, loader, path);
    if (!resolveResult.ok) {
        if (outError != nullptr) {
            *outError = resolveResult.error;
        }
        return false;
    }

    outScene = std::move(resolveResult.resolved.scene);
    return true;
}

bool RuntimeScene::instantiate(const shared::Scene &scene)
{
    return instantiate(scene, {});
}

bool RuntimeScene::instantiate(const shared::Scene &scene, std::string sourcePath)
{
    clear();
    m_name = scene.name;
    m_sourcePath = std::move(sourcePath);
    m_lightingEnabled = scene.lightingEnabled;
    m_ambientColor = scene.ambientColor;
    m_ambientIntensity = scene.ambientIntensity;
    m_lightingQuality = scene.lightingQuality;

    // pass 1: create every entity and populate the id lookup map so order never matters
    for (const auto &src : scene.entities) {
        if (src.id == shared::kInvalidEntityId || m_idToEntity.contains(src.id)) {
            continue;
        }
        const entt::entity handle = m_registry.create();
        m_registry.emplace<IdComponent>(handle, src.id);
        m_registry.emplace<NameComponent>(handle, src.name);
        m_registry.emplace<TransformComponent>(handle, src.transform);
        m_registry.emplace<HierarchyComponent>(handle, src.parent, src.visible, src.enabled);
        m_registry.emplace<WorldTransformComponent>(handle, shared::Mat3(1.0f));

        for (const auto &comp : src.components) {
            std::visit(
                [this, handle](const auto &c) {
                    emplaceComponent(m_registry, handle, c);
                },
                comp);
        }

        if (!src.signalConnections.empty()) {
            m_registry.emplace<SignalConnectionsComponent>(handle, src.signalConnections);
        }

        m_idToEntity.emplace(src.id, handle);
        m_nextEntityId = std::max(m_nextEntityId, src.id + 1);
    }

    // pass 2: drop missing parent links and guard against cycles
    auto view = m_registry.view<IdComponent, HierarchyComponent>();
    for (const entt::entity entity : view) {
        const auto &idComp = view.get<IdComponent>(entity);
        auto &hierarchy = view.get<HierarchyComponent>(entity);
        if (hierarchy.parent == shared::kInvalidEntityId) {
            continue;
        }
        if (hierarchy.parent == idComp.id || !m_idToEntity.contains(hierarchy.parent) || hasParentCycle(m_registry, entity, idComp.id, m_idToEntity)) {
            hierarchy.parent = shared::kInvalidEntityId;
        }
    }

    updateWorldTransforms();
    return true;
}

bool RuntimeScene::loadFromFile(const std::string &path, std::string *outError)
{
    shared::Scene resolved;
    if (!loadResolvedFromFile(path, resolved, outError)) {
        return false;
    }
    return instantiate(resolved, path);
}

shared::EntityId RuntimeScene::allocateEntityId()
{
    while (m_nextEntityId == shared::kInvalidEntityId || m_idToEntity.contains(m_nextEntityId)) {
        ++m_nextEntityId;
    }
    return m_nextEntityId++;
}

entt::entity RuntimeScene::createEntity(const std::string &name, const shared::Transform &transform, shared::EntityId parentId)
{
    const shared::EntityId id = allocateEntityId();
    const shared::EntityId validatedParent = (parentId != shared::kInvalidEntityId && m_idToEntity.contains(parentId)) ? parentId : shared::kInvalidEntityId;

    const entt::entity handle = m_registry.create();
    m_registry.emplace<IdComponent>(handle, id);
    m_registry.emplace<NameComponent>(handle, name);
    m_registry.emplace<TransformComponent>(handle, transform);
    m_registry.emplace<HierarchyComponent>(handle, validatedParent);
    m_registry.emplace<WorldTransformComponent>(handle, shared::Mat3(1.0f));

    m_idToEntity.emplace(id, handle);
    updateWorldTransforms();
    return handle;
}

bool RuntimeScene::addComponentFromData(entt::entity entity, const shared::ComponentData &data)
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }
    if (std::holds_alternative<shared::SceneInstanceComponent>(data)) {
        return false;
    }

    std::visit(
        [this, entity](const auto &c) {
            using T = std::decay_t<decltype(c)>;
            if constexpr (!std::is_same_v<T, shared::SceneInstanceComponent>) {
                emplaceComponent(m_registry, entity, c);
            }
        },
        data);
    return true;
}

bool RuntimeScene::setParent(entt::entity entity, shared::EntityId newParentId, bool keepWorldTransform)
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }
    const auto *idComp = m_registry.try_get<IdComponent>(entity);
    auto *hierarchy = m_registry.try_get<HierarchyComponent>(entity);
    if (!idComp || !hierarchy || idComp->id == newParentId) {
        return false;
    }

    if (newParentId != shared::kInvalidEntityId) {
        if (!m_idToEntity.contains(newParentId)) {
            return false;
        }
        // reject cycles by walking up the proposed parent chain
        shared::EntityId currentId = newParentId;
        std::size_t remaining = m_idToEntity.size();
        while (currentId != shared::kInvalidEntityId && remaining > 0) {
            if (currentId == idComp->id) {
                return false;
            }
            const auto it = m_idToEntity.find(currentId);
            if (it == m_idToEntity.end()) {
                break;
            }
            const auto *ancestorHierarchy = m_registry.try_get<HierarchyComponent>(it->second);
            if (!ancestorHierarchy) {
                break;
            }
            currentId = ancestorHierarchy->parent;
            --remaining;
        }
    }

    if (keepWorldTransform && hierarchy->parent != newParentId) {
        updateWorldTransforms();
        auto *tr = m_registry.try_get<TransformComponent>(entity);
        const auto *world = m_registry.try_get<WorldTransformComponent>(entity);
        if (tr && world) {
            shared::Mat3 newParentWorld(1.0f);
            if (newParentId != shared::kInvalidEntityId) {
                const entt::entity parentHandle = m_idToEntity.at(newParentId);
                if (const auto *parentWorldComp = m_registry.try_get<WorldTransformComponent>(parentHandle)) {
                    newParentWorld = parentWorldComp->world;
                }
            }
            if (std::abs(glm::determinant(newParentWorld)) > 1e-8f) {
                tr->local = shared::Transform::fromMatrix(glm::inverse(newParentWorld) * world->world);
            }
        }
    }

    hierarchy->parent = newParentId;
    updateWorldTransforms();
    return true;
}

entt::entity RuntimeScene::getParent(entt::entity entity) const
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return entt::null;
    }
    const auto *hierarchy = m_registry.try_get<HierarchyComponent>(entity);
    if (!hierarchy || hierarchy->parent == shared::kInvalidEntityId) {
        return entt::null;
    }
    const entt::entity parent = findEntity(hierarchy->parent);
    return (parent != entt::null && m_registry.valid(parent)) ? parent : entt::null;
}

std::vector<entt::entity> RuntimeScene::getChildren(entt::entity parent) const
{
    std::vector<entt::entity> children;
    if (parent == entt::null || !m_registry.valid(parent)) {
        return children;
    }
    const auto *parentIdComp = m_registry.try_get<IdComponent>(parent);
    if (!parentIdComp || parentIdComp->id == shared::kInvalidEntityId) {
        return children;
    }

    const auto view = m_registry.view<HierarchyComponent>();
    for (const entt::entity candidate : view) {
        if (view.get<HierarchyComponent>(candidate).parent == parentIdComp->id) {
            children.push_back(candidate);
        }
    }
    return children;
}

entt::entity RuntimeScene::findChild(entt::entity parent, std::string_view name, bool recursive) const
{
    if (parent == entt::null || !m_registry.valid(parent)) {
        return entt::null;
    }
    const auto *parentIdComp = m_registry.try_get<IdComponent>(parent);
    if (!parentIdComp || parentIdComp->id == shared::kInvalidEntityId) {
        return entt::null;
    }

    if (!recursive) {
        const auto view = m_registry.view<HierarchyComponent, NameComponent>();
        for (const entt::entity candidate : view) {
            if (view.get<HierarchyComponent>(candidate).parent == parentIdComp->id && view.get<NameComponent>(candidate).name == name) {
                return candidate;
            }
        }
        return entt::null;
    }

    std::unordered_set<entt::entity> visited;
    std::queue<entt::entity> pending;
    visited.insert(parent);
    for (const entt::entity child : getChildren(parent)) {
        if (visited.insert(child).second) {
            pending.push(child);
        }
    }

    while (!pending.empty()) {
        const entt::entity current = pending.front();
        pending.pop();
        if (const auto *nameComp = m_registry.try_get<NameComponent>(current); nameComp && nameComp->name == name) {
            return current;
        }
        for (const entt::entity child : getChildren(current)) {
            if (visited.insert(child).second) {
                pending.push(child);
            }
        }
    }
    return entt::null;
}

entt::entity RuntimeScene::findByPath(entt::entity root, std::string_view path) const
{
    if (root == entt::null || !m_registry.valid(root) || path.empty()) {
        return entt::null;
    }

    entt::entity current = root;
    std::size_t pos = 0;
    bool visitedSegment = false;
    while (pos <= path.size()) {
        const std::size_t slash = path.find('/', pos);
        const std::string_view segment = (slash == std::string_view::npos) ? path.substr(pos) : path.substr(pos, slash - pos);
        if (!segment.empty()) {
            visitedSegment = true;
            if (segment == ".") {
                // stay on current entity
            } else if (segment == "..") {
                current = getParent(current);
            } else {
                current = findChild(current, segment, false);
            }
            if (current == entt::null) {
                return entt::null;
            }
        }
        if (slash == std::string_view::npos) {
            break;
        }
        pos = slash + 1;
    }

    return visitedSegment ? current : entt::null;
}

bool RuntimeScene::isDescendantOf(entt::entity entity, entt::entity ancestor) const
{
    if (entity == entt::null || ancestor == entt::null || entity == ancestor) {
        return false;
    }
    if (!m_registry.valid(entity) || !m_registry.valid(ancestor)) {
        return false;
    }

    entt::entity current = getParent(entity);
    std::size_t remaining = m_idToEntity.size();
    while (current != entt::null && remaining > 0) {
        if (current == ancestor) {
            return true;
        }
        current = getParent(current);
        --remaining;
    }
    return false;
}

bool RuntimeScene::setEntityVisible(entt::entity entity, bool visible)
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }
    auto *hierarchy = m_registry.try_get<HierarchyComponent>(entity);
    if (hierarchy == nullptr) {
        return false;
    }
    hierarchy->visible = visible;
    return true;
}

bool RuntimeScene::isEntityVisible(entt::entity entity) const
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }
    const auto *hierarchy = m_registry.try_get<HierarchyComponent>(entity);
    return hierarchy != nullptr ? hierarchy->visible : false;
}

bool RuntimeScene::setEntityEnabled(entt::entity entity, bool enabled)
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }
    auto *hierarchy = m_registry.try_get<HierarchyComponent>(entity);
    if (hierarchy == nullptr) {
        return false;
    }
    hierarchy->enabled = enabled;
    return true;
}

bool RuntimeScene::isEntityEnabled(entt::entity entity) const
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }
    const auto *hierarchy = m_registry.try_get<HierarchyComponent>(entity);
    return hierarchy != nullptr ? hierarchy->enabled : false;
}

bool RuntimeScene::isEntityVisibleInHierarchy(entt::entity entity) const
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }

    entt::entity current = entity;
    std::size_t remaining = m_idToEntity.size();
    while (current != entt::null && remaining > 0) {
        if (const auto *hierarchy = m_registry.try_get<HierarchyComponent>(current); hierarchy != nullptr && !hierarchy->visible) {
            return false;
        }
        if (const auto *sprite = m_registry.try_get<SpriteComponent>(current); sprite != nullptr && !sprite->visible) {
            return false;
        }
        if (const auto *tilemap = m_registry.try_get<TilemapComponent>(current); tilemap != nullptr && !tilemap->visible) {
            return false;
        }
        current = getParent(current);
        --remaining;
    }
    return true;
}

bool RuntimeScene::isEntityEnabledInHierarchy(entt::entity entity) const
{
    if (entity == entt::null || !m_registry.valid(entity)) {
        return false;
    }

    entt::entity current = entity;
    std::size_t remaining = m_idToEntity.size();
    while (current != entt::null && remaining > 0) {
        if (const auto *hierarchy = m_registry.try_get<HierarchyComponent>(current); hierarchy != nullptr && !hierarchy->enabled) {
            return false;
        }
        if (const auto *pointLight = m_registry.try_get<PointLight2DComponent>(current); pointLight != nullptr && !pointLight->enabled) {
            return false;
        }
        if (const auto *dirLight = m_registry.try_get<DirectionalLight2DComponent>(current); dirLight != nullptr && !dirLight->enabled) {
            return false;
        }
        if (const auto *occluder = m_registry.try_get<LightOccluder2DComponent>(current); occluder != nullptr && !occluder->enabled) {
            return false;
        }
        current = getParent(current);
        --remaining;
    }
    return true;
}

SpawnResult
RuntimeScene::instantiatePrefab(const shared::Scene &prefab, const shared::Transform &rootTransform, bool applyRootTransform, shared::EntityId parentId)
{
    SpawnResult result;
    if (prefab.entities.empty()) {
        return result;
    }

    const shared::EntityId validatedParent = (parentId != shared::kInvalidEntityId && m_idToEntity.contains(parentId)) ? parentId : shared::kInvalidEntityId;

    std::unordered_map<shared::EntityId, shared::EntityId> localToNewId;
    localToNewId.reserve(prefab.entities.size());
    result.entities.reserve(prefab.entities.size());

    // pass 1: allocate fresh ids and create entities before remapping links
    for (const auto &src : prefab.entities) {
        if (src.id == shared::kInvalidEntityId || localToNewId.contains(src.id)) {
            continue;
        }
        const shared::EntityId newId = allocateEntityId();
        localToNewId.emplace(src.id, newId);

        const entt::entity handle = m_registry.create();
        shared::Transform transform = src.transform;
        if (applyRootTransform && src.parent == shared::kInvalidEntityId) {
            transform.position = rootTransform.position;
            transform.rotation = rootTransform.rotation;
        }

        m_registry.emplace<IdComponent>(handle, newId);
        m_registry.emplace<NameComponent>(handle, src.name);
        m_registry.emplace<TransformComponent>(handle, transform);
        m_registry.emplace<HierarchyComponent>(handle, shared::kInvalidEntityId, src.visible, src.enabled);
        m_registry.emplace<WorldTransformComponent>(handle, shared::Mat3(1.0f));

        for (const auto &comp : src.components) {
            std::visit(
                [this, handle](const auto &c) {
                    emplaceComponent(m_registry, handle, c);
                },
                comp);
        }

        if (!src.signalConnections.empty()) {
            m_registry.emplace<SignalConnectionsComponent>(handle, src.signalConnections);
        }

        m_idToEntity.emplace(newId, handle);
        result.entities.push_back(handle);
        if (src.parent == shared::kInvalidEntityId && result.root == entt::null) {
            result.root = handle;
        }
    }

    if (result.root == entt::null && !result.entities.empty()) {
        result.root = result.entities.front();
    }

    // pass 2: remap parent links, signal targets, and animation track targets
    for (const auto &src : prefab.entities) {
        const auto mappedIt = localToNewId.find(src.id);
        if (mappedIt == localToNewId.end()) {
            continue;
        }
        const entt::entity handle = findEntity(mappedIt->second);
        if (handle == entt::null) {
            continue;
        }

        auto &hierarchy = m_registry.get<HierarchyComponent>(handle);
        if (src.parent == shared::kInvalidEntityId) {
            hierarchy.parent = validatedParent;
        } else {
            const auto parentIt = localToNewId.find(src.parent);
            hierarchy.parent = (parentIt != localToNewId.end()) ? parentIt->second : validatedParent;
        }

        if (auto *sigComp = m_registry.try_get<SignalConnectionsComponent>(handle)) {
            std::erase_if(sigComp->connections, [&localToNewId](shared::SignalConnection &conn) {
                const auto targetIt = localToNewId.find(conn.target);
                if (targetIt == localToNewId.end()) {
                    return true;
                }
                conn.target = targetIt->second;
                return false;
            });
            if (sigComp->connections.empty()) {
                m_registry.remove<SignalConnectionsComponent>(handle);
            }
        }

        if (auto *cam = m_registry.try_get<Camera2DComponent>(handle)) {
            if (cam->followTarget != shared::kInvalidEntityId) {
                const auto targetIt = localToNewId.find(cam->followTarget);
                cam->followTarget = (targetIt != localToNewId.end()) ? targetIt->second : shared::kInvalidEntityId;
            }
        }

        if (auto *player = m_registry.try_get<AnimationPlayerComponent>(handle)) {
            for (auto &clip : player->clips) {
                std::erase_if(clip.tracks, [&localToNewId](shared::PropertyAnimationTrack &track) {
                    if (track.targetEntityId == shared::kInvalidEntityId) {
                        return false;
                    }
                    const auto targetIt = localToNewId.find(track.targetEntityId);
                    if (targetIt == localToNewId.end()) {
                        return true;
                    }
                    track.targetEntityId = targetIt->second;
                    return false;
                });
            }
        }
    }

    updateWorldTransforms();
    return result;
}

SpawnResult RuntimeScene::instantiatePrefabFromFile(const std::string &path,
                                                    const shared::Transform &rootTransform,
                                                    bool applyRootTransform,
                                                    shared::EntityId parentId,
                                                    std::string *outError)
{
    shared::Scene resolved;
    if (!loadResolvedFromFile(path, resolved, outError)) {
        return {};
    }
    return instantiatePrefab(resolved, rootTransform, applyRootTransform, parentId);
}

SpawnResult RuntimeScene::instantiatePrefabFromSource(const std::string &path,
                                                      const ResourceManager &resources,
                                                      const shared::Transform &rootTransform,
                                                      bool applyRootTransform,
                                                      shared::EntityId parentId,
                                                      std::string *outError)
{
    shared::Scene resolved;
    if (!loadResolvedFromSource(path, resources, resolved, outError)) {
        return {};
    }
    return instantiatePrefab(resolved, rootTransform, applyRootTransform, parentId);
}

std::vector<entt::entity> RuntimeScene::collectSubtree(entt::entity root) const
{
    std::vector<entt::entity> result;
    if (root == entt::null || !m_registry.valid(root)) {
        return result;
    }

    std::unordered_map<shared::EntityId, std::vector<entt::entity>> childrenByParent;
    const auto view = m_registry.view<HierarchyComponent>();
    for (const entt::entity entity : view) {
        const shared::EntityId parent = view.get<HierarchyComponent>(entity).parent;
        if (parent != shared::kInvalidEntityId) {
            childrenByParent[parent].push_back(entity);
        }
    }

    std::unordered_set<entt::entity> visited;
    std::queue<entt::entity> pending;
    pending.push(root);
    visited.insert(root);

    while (!pending.empty()) {
        const entt::entity current = pending.front();
        pending.pop();
        result.push_back(current);

        const auto *idComp = m_registry.try_get<IdComponent>(current);
        if (!idComp) {
            continue;
        }
        const auto childrenIt = childrenByParent.find(idComp->id);
        if (childrenIt == childrenByParent.end()) {
            continue;
        }
        for (const entt::entity child : childrenIt->second) {
            if (visited.insert(child).second) {
                pending.push(child);
            }
        }
    }

    return result;
}

std::vector<shared::EntityId> RuntimeScene::destroyEntities(std::span<const entt::entity> entities)
{
    std::vector<shared::EntityId> removedIds;
    removedIds.reserve(entities.size());

    for (const entt::entity entity : entities) {
        if (entity == entt::null || !m_registry.valid(entity)) {
            continue;
        }
        if (const auto *idComp = m_registry.try_get<IdComponent>(entity)) {
            removedIds.push_back(idComp->id);
            m_idToEntity.erase(idComp->id);
        }
        m_registry.destroy(entity);
    }

    return removedIds;
}

std::vector<shared::EntityId> RuntimeScene::destroyEntitySubtree(entt::entity root)
{
    const std::vector<entt::entity> subtree = collectSubtree(root);
    return destroyEntities(subtree);
}

void RuntimeScene::clear()
{
    m_name.clear();
    m_sourcePath.clear();
    m_lightingEnabled = false;
    m_ambientColor = {0.15f, 0.15f, 0.2f, 1.0f};
    m_ambientIntensity = 1.0f;
    m_lightingQuality = shared::LightingQuality::Quality;
    m_registry.clear();
    m_idToEntity.clear();
    m_nextEntityId = 1;
}

void RuntimeScene::updateWorldTransforms()
{
    const std::size_t maxDepth = m_idToEntity.size();
    auto view = m_registry.view<TransformComponent, HierarchyComponent, WorldTransformComponent>();
    for (const entt::entity entity : view) {
        shared::Mat3 world = view.get<TransformComponent>(entity).local.toMatrix();
        shared::EntityId currentParent = view.get<HierarchyComponent>(entity).parent;
        std::size_t remaining = maxDepth;
        while (currentParent != shared::kInvalidEntityId && remaining > 0) {
            const auto it = m_idToEntity.find(currentParent);
            if (it == m_idToEntity.end()) {
                break;
            }
            const entt::entity parentEntity = it->second;
            world = m_registry.get<TransformComponent>(parentEntity).local.toMatrix() * world;
            currentParent = m_registry.get<HierarchyComponent>(parentEntity).parent;
            --remaining;
        }
        view.get<WorldTransformComponent>(entity).world = world;
    }
}

entt::entity RuntimeScene::findEntity(shared::EntityId id) const
{
    const auto it = m_idToEntity.find(id);
    return it != m_idToEntity.end() ? it->second : entt::null;
}

entt::entity RuntimeScene::findPrimaryCamera() const
{
    const auto view = m_registry.view<Camera2DComponent>();
    for (const entt::entity entity : view) {
        if (view.get<Camera2DComponent>(entity).primary) {
            return entity;
        }
    }
    return entt::null;
}

std::optional<shared::Camera2D> RuntimeScene::buildPrimaryCamera(float viewportWidth, float viewportHeight) const
{
    const entt::entity cameraEntity = findPrimaryCamera();
    if (cameraEntity == entt::null) {
        return std::nullopt;
    }

    const auto &camComp = m_registry.get<Camera2DComponent>(cameraEntity);
    shared::Camera2D camera;
    camera.setViewportSize(viewportWidth, viewportHeight);
    camera.zoom = camComp.zoom;
    camera.nearPlane = camComp.nearPlane;
    camera.farPlane = camComp.farPlane;

    if (camComp.positionSmoothingEnabled && camComp.hasSmoothedPosition) {
        camera.position = camComp.smoothedPosition;
    } else if (camComp.followTarget != shared::kInvalidEntityId) {
        const entt::entity targetEntity = findEntity(camComp.followTarget);
        if (targetEntity != entt::null) {
            if (const auto *targetWorld = m_registry.try_get<WorldTransformComponent>(targetEntity)) {
                camera.position = shared::Vec2(targetWorld->world[2][0], targetWorld->world[2][1]) + camComp.followOffset;
            }
        } else if (const auto *world = m_registry.try_get<WorldTransformComponent>(cameraEntity)) {
            camera.position = shared::Vec2(world->world[2][0], world->world[2][1]);
        }
    } else if (const auto *world = m_registry.try_get<WorldTransformComponent>(cameraEntity)) {
        camera.position = shared::Vec2(world->world[2][0], world->world[2][1]);
    }

    if (const auto *world = m_registry.try_get<WorldTransformComponent>(cameraEntity)) {
        camera.rotation = camComp.ignoreRotation ? 0.0f : std::atan2(world->world[0][1], world->world[0][0]);
    }

    if (camComp.limitsEnabled) {
        camera.position = clampCameraPosition(camera.position,
                                              viewportWidth,
                                              viewportHeight,
                                              camComp.zoom,
                                              camComp.limitLeft,
                                              camComp.limitRight,
                                              camComp.limitBottom,
                                              camComp.limitTop);
    }

    camera.position += camComp.shakeOffset;
    camera.rotation += camComp.shakeRotation;

    return camera;
}

} // namespace kaira::runtime
