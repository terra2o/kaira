// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/camera2d.hpp"
#include "kaira/shared/components.hpp"
#include "kaira/shared/math.hpp"
#include "kaira/shared/scene.hpp"

#include <entt.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kaira::runtime
{

class ResourceManager;

/// persistent scene identifier component matching `kaira::shared::EntityId`
struct IdComponent {
    shared::EntityId id = shared::kInvalidEntityId; ///< unique entity id within the scene
};

/// display name component for a runtime entity
struct NameComponent {
    std::string name; ///< entity name
};

/// local 2D transform component
struct TransformComponent {
    shared::Transform2D local{}; ///< local position, rotation, and scale
};

/// parent link and entity-level visibility/active state referencing another entity in the same `RuntimeScene`
struct HierarchyComponent {
    shared::EntityId parent = shared::kInvalidEntityId; ///< parent entity id, or `kInvalidEntityId` for roots
    bool visible = true; ///< whether this entity and its subtree are rendered
    bool enabled = true; ///< whether this entity and its subtree are active at runtime
};

/// cached world-space 3x3 affine transform matrix
struct WorldTransformComponent {
    shared::Mat3 world{1.0f}; ///< world-space matrix computed from the entity hierarchy
};

/// runtime 2D sprite component extending `shared::SpriteComponent` with computed frame UVs
struct SpriteComponent : shared::SpriteComponent {
    shared::Vec2 uvMin{0.0f, 0.0f}; ///< normalized top-left UV corner (0..1)
    shared::Vec2 uvMax{1.0f, 1.0f}; ///< normalized bottom-right UV corner (0..1)
};

/// runtime sprite sheet flipbook animation component and playback state
struct AnimatedSprite2DComponent : shared::AnimatedSprite2DComponent {
    std::string currentClip; ///< name of the currently active clip, or empty if none
    int currentFrame = 0; ///< current 0-based sprite sheet frame index
    double frameAccumulator = 0.0; ///< elapsed seconds accumulated toward the next frame step
    bool playing = false; ///< true while advancing frames each update
    bool finishedEmitted = false; ///< tracks whether `animation_finished` already fired for the current one-shot run
};

/// runtime property animation player component and playback state
struct AnimationPlayerComponent : shared::AnimationPlayerComponent {
    std::string currentClip; ///< name of the currently active clip, or empty if none
    double currentTime = 0.0; ///< current playback time in seconds within `currentClip`
    float speedScale = 1.0f; ///< runtime speed multiplier layered on top of the clip's own speed
    bool playing = false; ///< true while advancing playback each update
    bool finishedEmitted = false; ///< tracks whether `property_animation_finished` already fired for this run
};

/// runtime 2D orthographic camera component extending `shared::Camera2DComponent` with smoothing and shake state
struct Camera2DComponent : shared::Camera2DComponent {
    bool hasSmoothedPosition = false; ///< true once `smoothedPosition` has been initialized
    shared::Vec2 smoothedPosition{0.0f, 0.0f}; ///< current interpolated world position
    float trauma = 0.0f; ///< current shake trauma in `[0, 1]`
    float shakeTime = 0.0f; ///< accumulated time driving shake oscillation
    shared::Vec2 shakeOffset{0.0f, 0.0f}; ///< computed per-frame world-space shake offset
    float shakeRotation = 0.0f; ///< computed per-frame Z rotation shake offset in radians
    float activeShakeOffset = -1.0f; ///< temporary offset override set by `triggerCameraShake` (`< 0` uses `shakeMaxOffset`)
    float activeShakeRotation = -1.0f; ///< temporary rotation override set by `triggerCameraShake` (`< 0` uses `shakeMaxRotation`)
    float activeShakeDecay = -1.0f; ///< temporary decay override set by `triggerCameraShake` (`< 0` uses `shakeDecay`)
};

/// runtime 2D collider component
using Collider2DComponent = shared::Collider2DComponent;

/// runtime 2D area component
using Area2DComponent = shared::Area2DComponent;

/// runtime 2D character body component
using CharacterBody2DComponent = shared::CharacterBody2DComponent;

/// runtime 2D static body component
using StaticBody2DComponent = shared::StaticBody2DComponent;

/// runtime 2D animatable (kinematic) body component
using AnimatableBody2DComponent = shared::AnimatableBody2DComponent;

/// runtime 2D dynamic rigid body component
using RigidBody2DComponent = shared::RigidBody2DComponent;

/// runtime audio source component
using AudioSourceComponent = shared::AudioSourceComponent;

/// runtime Lua script component
using ScriptComponent = shared::ScriptComponent;

/// runtime component holding authored outgoing signal connections for an entity
struct SignalConnectionsComponent {
    std::vector<shared::SignalConnection> connections; ///< connections emitted by this entity
};

/// runtime 2D tilemap component
using TilemapComponent = shared::TilemapComponent;

/// live simulation state for a single 2D particle
struct Particle2D {
    shared::Vec2 position{0.0f, 0.0f}; ///< position in world space or emitter-local space
    shared::Vec2 velocity{0.0f, 0.0f}; ///< velocity in units/sec
    float rotation = 0.0f; ///< rotation angle in radians
    float angularVelocity = 0.0f; ///< angular velocity in radians/sec
    float age = 0.0f; ///< elapsed seconds since spawn
    float lifetime = 1.0f; ///< total lifetime in seconds
    float sizeStart = 0.25f; ///< quad side length at spawn
    float sizeEnd = 0.0f; ///< quad side length at end of lifetime
    shared::Vec4 colorStart{1.0f, 1.0f, 1.0f, 1.0f}; ///< RGBA color at spawn
    shared::Vec4 colorEnd{1.0f, 1.0f, 1.0f, 0.0f}; ///< RGBA color at end of lifetime
};

/// runtime 2D CPU particle emitter component and simulation state
struct ParticleEmitter2DComponent : shared::ParticleEmitter2DComponent {
    std::vector<Particle2D> particles; ///< currently live particles
    float emitAccumulator = 0.0f; ///< fractional particle accumulator for continuous emission
    bool finishedEmitted = false; ///< tracks whether `"particles_finished"` already fired
    bool initialized = false; ///< true once the emitter PRNG has been seeded
    std::uint32_t rngState = 1u; ///< per-emitter xorshift32 state
};

/// runtime 2D radial point light component
using PointLight2DComponent = shared::PointLight2DComponent;

/// runtime 2D directional light component
using DirectionalLight2DComponent = shared::DirectionalLight2DComponent;

/// runtime 2D shadow caster shape used by shadow-casting point lights
using LightOccluder2DComponent = shared::LightOccluder2DComponent;

/// outcome of instantiating a prefab into an existing `RuntimeScene`
struct SpawnResult {
    entt::entity root = entt::null; ///< first root entity created from the prefab, or `entt::null` on failure
    std::vector<entt::entity> entities; ///< all entities created from the prefab in creation order
};

/// EnTT-backed runtime scene used for both simulation and rendering
class RuntimeScene
{
public:
    RuntimeScene() = default;

    /// loads and resolves a `.kscene` file into `outScene` without modifying the active registry
    static bool loadResolvedFromFile(const std::string &path, shared::Scene &outScene, std::string *outError = nullptr);
    /// loads a `.kscene` (and any referenced prefabs) through `resources` when an asset source is active;
    /// prefers cooked `.ksceneb` files when reading from a packed archive and falls back to plain-text `.kscene`
    static bool loadResolvedFromSource(const std::string &path, const ResourceManager &resources, shared::Scene &outScene, std::string *outError = nullptr);
    /// clears the current registry and instantiates all entities from `scene`
    bool instantiate(const shared::Scene &scene);
    /// clears the current registry, instantiates all entities from `scene`, and records `sourcePath`
    bool instantiate(const shared::Scene &scene, std::string sourcePath);
    /// loads a `.kscene` file from disk and instantiates it into this runtime scene
    bool loadFromFile(const std::string &path, std::string *outError = nullptr);
    /// allocates a fresh `EntityId` unused in this scene
    [[nodiscard]] shared::EntityId allocateEntityId();
    /// creates a new empty entity with id, name, local transform, hierarchy, and world transform components
    entt::entity createEntity(const std::string &name = {}, const shared::Transform2D &transform = {}, shared::EntityId parentId = shared::kInvalidEntityId);
    /// attaches or replaces runtime component `T` on a valid `entity`
    template<typename T, typename... Args>
    T &addComponent(entt::entity entity, Args &&...args)
    {
        return m_registry.emplace_or_replace<T>(entity, std::forward<Args>(args)...);
    }
    /// removes runtime component `T` from `entity` if present; returns true when removed
    template<typename T>
    bool removeComponent(entt::entity entity)
    {
        if (entity == entt::null || !m_registry.valid(entity)) {
            return false;
        }
        return m_registry.remove<T>(entity) > 0;
    }
    /// returns true when `entity` is valid and carries component `T`
    template<typename T>
    [[nodiscard]] bool hasComponent(entt::entity entity) const
    {
        return entity != entt::null && m_registry.valid(entity) && m_registry.all_of<T>(entity);
    }
    /// returns a pointer to component `T` on `entity`, or `nullptr` if absent
    template<typename T>
    [[nodiscard]] T *getComponent(entt::entity entity)
    {
        return (entity != entt::null && m_registry.valid(entity)) ? m_registry.try_get<T>(entity) : nullptr;
    }
    /// returns a const pointer to component `T` on `entity`, or `nullptr` if absent
    template<typename T>
    [[nodiscard]] const T *getComponent(entt::entity entity) const
    {
        return (entity != entt::null && m_registry.valid(entity)) ? m_registry.try_get<T>(entity) : nullptr;
    }
    /// attaches or replaces the runtime component matching `data` on `entity`; returns false for invalid entities or `SceneInstanceComponent`
    bool addComponentFromData(entt::entity entity, const shared::ComponentData &data);
    /// reparents `entity` under `newParentId` (`kInvalidEntityId` for root); returns false if invalid, missing, or would create a cycle
    bool setParent(entt::entity entity, shared::EntityId newParentId, bool keepWorldTransform = false);
    /// returns the parent entity handle for `entity`, or `entt::null` for root or invalid entities
    [[nodiscard]] entt::entity getParent(entt::entity entity) const;
    /// returns direct child entities of `parent`
    [[nodiscard]] std::vector<entt::entity> getChildren(entt::entity parent) const;
    /// returns the first child of `parent` matching `name` (direct only unless `recursive` is true), or `entt::null` if absent
    [[nodiscard]] entt::entity findChild(entt::entity parent, std::string_view name, bool recursive = false) const;
    /// resolves a `'/'`-separated relative hierarchy path (supports `.` and `..`) starting from `root`
    [[nodiscard]] entt::entity findByPath(entt::entity root, std::string_view path) const;
    /// returns true when `ancestor` appears in `entity`'s parent chain
    [[nodiscard]] bool isDescendantOf(entt::entity entity, entt::entity ancestor) const;
    /// sets the entity-level `visible` flag on `entity`
    bool setEntityVisible(entt::entity entity, bool visible);
    /// returns the entity-level `visible` flag on `entity` (false when invalid)
    [[nodiscard]] bool isEntityVisible(entt::entity entity) const;
    /// sets the entity-level `enabled` flag on `entity`
    bool setEntityEnabled(entt::entity entity, bool enabled);
    /// returns the entity-level `enabled` flag on `entity` (false when invalid)
    [[nodiscard]] bool isEntityEnabled(entt::entity entity) const;
    /// returns true when `entity` and all ancestors have entity-level `visible == true` and no hidden `SpriteComponent` or `TilemapComponent`
    [[nodiscard]] bool isEntityVisibleInHierarchy(entt::entity entity) const;
    /// returns true when `entity` and all ancestors have entity-level `enabled == true` and no disabled light or occluder component
    [[nodiscard]] bool isEntityEnabledInHierarchy(entt::entity entity) const;
    /// appends all entities from `prefab` into this scene with remapped ids, parents, signal targets, and animation track targets
    SpawnResult instantiatePrefab(const shared::Scene &prefab,
                                  const shared::Transform2D &rootTransform = {},
                                  bool applyRootTransform = false,
                                  shared::EntityId parentId = shared::kInvalidEntityId);
    /// loads and resolves a `.kscene` prefab from disk and appends it into this scene
    SpawnResult instantiatePrefabFromFile(const std::string &path,
                                          const shared::Transform2D &rootTransform = {},
                                          bool applyRootTransform = false,
                                          shared::EntityId parentId = shared::kInvalidEntityId,
                                          std::string *outError = nullptr);
    /// loads and resolves a prefab through `resources` (preferring `.ksceneb` when packed) and appends it into this scene
    SpawnResult instantiatePrefabFromSource(const std::string &path,
                                            const ResourceManager &resources,
                                            const shared::Transform2D &rootTransform = {},
                                            bool applyRootTransform = false,
                                            shared::EntityId parentId = shared::kInvalidEntityId,
                                            std::string *outError = nullptr);
    /// collects `root` and all of its descendants in breadth-first order
    [[nodiscard]] std::vector<entt::entity> collectSubtree(entt::entity root) const;
    /// removes the given entities from the registry and id lookup map, returning their `EntityId`s
    std::vector<shared::EntityId> destroyEntities(std::span<const entt::entity> entities);
    /// removes `root` and all of its descendants from the registry and id lookup map, returning their `EntityId`s
    std::vector<shared::EntityId> destroyEntitySubtree(entt::entity root);
    /// removes all entities and clears the id lookup map
    void clear();
    /// recomputes world-space transform matrices for all entities in the hierarchy
    void updateWorldTransforms();

    /// finds the EnTT entity handle for a serialized `EntityId`, or `entt::null` if absent
    [[nodiscard]] entt::entity findEntity(shared::EntityId id) const;
    /// returns the entity marked with a primary `Camera2DComponent`, or `entt::null` if none exists
    [[nodiscard]] entt::entity findPrimaryCamera() const;
    /// builds a `Camera2D` from the primary `Camera2DComponent` and its world transform if present
    [[nodiscard]] std::optional<shared::Camera2D> buildPrimaryCamera(float viewportWidth, float viewportHeight) const;
    /// returns the scene display name
    [[nodiscard]] const std::string &name() const
    {
        return m_name;
    }
    /// returns the `.kscene` file path this scene was loaded from, or empty for in-memory scenes
    [[nodiscard]] const std::string &sourcePath() const
    {
        return m_sourcePath;
    }
    /// enables or disables the 2D lightmap pass for this scene
    void setLightingEnabled(bool enabled)
    {
        m_lightingEnabled = enabled;
    }
    /// returns true when the 2D lightmap pass is enabled for this scene
    [[nodiscard]] bool lightingEnabled() const
    {
        return m_lightingEnabled;
    }
    /// sets the base ambient RGB color (linear 0..1)
    void setAmbientColor(const shared::Vec4 &color)
    {
        m_ambientColor = color;
    }
    /// returns the base ambient color
    [[nodiscard]] const shared::Vec4 &ambientColor() const
    {
        return m_ambientColor;
    }
    /// sets the multiplier applied to `ambientColor`
    void setAmbientIntensity(float intensity)
    {
        m_ambientIntensity = intensity;
    }
    /// returns the multiplier applied to `ambientColor`
    [[nodiscard]] float ambientIntensity() const
    {
        return m_ambientIntensity;
    }
    /// sets the lightmap resolution and precision preset
    void setLightingQuality(shared::LightingQuality quality)
    {
        m_lightingQuality = quality;
    }
    /// returns the active lightmap resolution and precision preset
    [[nodiscard]] shared::LightingQuality lightingQuality() const
    {
        return m_lightingQuality;
    }
    /// returns true when no entities are present
    [[nodiscard]] bool empty() const
    {
        return m_idToEntity.empty();
    }
    /// returns the underlying EnTT registry
    [[nodiscard]] entt::registry &registry()
    {
        return m_registry;
    }
    /// returns the underlying EnTT registry (const)
    [[nodiscard]] const entt::registry &registry() const
    {
        return m_registry;
    }

private:
    std::string m_name;
    std::string m_sourcePath;
    bool m_lightingEnabled = false;
    shared::Vec4 m_ambientColor{0.15f, 0.15f, 0.2f, 1.0f};
    float m_ambientIntensity = 1.0f;
    shared::LightingQuality m_lightingQuality = shared::LightingQuality::Quality;
    entt::registry m_registry;
    std::unordered_map<shared::EntityId, entt::entity> m_idToEntity;
    shared::EntityId m_nextEntityId = 1;
};

} // namespace kaira::runtime
