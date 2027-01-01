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
    shared::Transform local{}; ///< local position, rotation, and scale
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

/// runtime 2D sprite component decoupled from authored string-based scene data
struct SpriteComponent {
    std::string texturePath; ///< project-relative texture path, or empty for a solid quad
    shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; ///< tint or fill color (RGBA, linear 0..1)
    shared::Vec2 size{1.0f, 1.0f}; ///< base world-space quad dimensions before entity scale
    int layer = 0; ///< draw order sorting layer (lower draws first)
    bool flipX = false; ///< mirror horizontally when true
    bool flipY = false; ///< mirror vertically when true
    bool visible = true; ///< whether the sprite is rendered
    shared::Vec2 uvMin{0.0f, 0.0f}; ///< normalized top-left UV corner (0..1)
    shared::Vec2 uvMax{1.0f, 1.0f}; ///< normalized bottom-right UV corner (0..1)
    std::string shaderPath; ///< project-relative SPIR-V fragment shader path, or empty for the default sprite shader
    std::vector<shared::SpriteShaderParam> shaderParams; ///< optional parameters packed into fragment push constants
    bool useAtlas = false; ///< sample only `atlasRegion` from the texture when true
    shared::SpriteAtlasRegion atlasRegion{}; ///< pixel-space sub-rectangle when `useAtlas` is true
};

/// runtime sprite sheet flipbook animation component and playback state
struct AnimatedSprite2DComponent {
    int columns = 1; ///< horizontal frame count in the sprite sheet
    int rows = 1; ///< vertical frame count in the sprite sheet
    std::string defaultClip; ///< clip started automatically when playback begins
    bool autoplay = true; ///< start `defaultClip` automatically on scene load
    std::vector<shared::SpriteAnimationClip> clips; ///< named animation clips
    std::string currentClip; ///< name of the currently active clip, or empty if none
    int currentFrame = 0; ///< current 0-based sprite sheet frame index
    double frameAccumulator = 0.0; ///< elapsed seconds accumulated toward the next frame step
    bool playing = false; ///< true while advancing frames each update
    bool finishedEmitted = false; ///< tracks whether `animation_finished` already fired for the current one-shot run
};

/// runtime property animation player component and playback state
struct AnimationPlayerComponent {
    std::string defaultClip; ///< clip started automatically when `autoplay` is enabled
    bool autoplay = false; ///< start `defaultClip` automatically on scene load
    std::vector<shared::PropertyAnimationClip> clips; ///< named property animation clips
    std::string currentClip; ///< name of the currently active clip, or empty if none
    double currentTime = 0.0; ///< current playback time in seconds within `currentClip`
    float speedScale = 1.0f; ///< runtime speed multiplier layered on top of the clip's own speed
    bool playing = false; ///< true while advancing playback each update
    bool finishedEmitted = false; ///< tracks whether `property_animation_finished` already fired for this run
};

/// runtime 2D orthographic camera component
struct Camera2DComponent {
    float zoom = 1.0f; ///< zoom factor (> 1 zooms in, < 1 zooms out)
    float nearPlane = -1.0f; ///< near clipping plane distance
    float farPlane = 1.0f; ///< far clipping plane distance
    bool primary = false; ///< marks the active scene camera when true
    bool ignoreRotation = false; ///< keep upright even when a parent entity rotates
    bool positionSmoothingEnabled = false; ///< interpolate camera position exponentially each frame
    float positionSmoothingSpeed = 5.0f; ///< exponential smoothing rate (higher snaps faster)
    shared::Vec2 followOffset{0.0f, 0.0f}; ///< world-space offset applied to the follow target position
    bool limitsEnabled = false; ///< clamp visible viewport edges inside the world-space limit rect
    float limitLeft = -10000.0f; ///< minimum world X coordinate visible in the viewport
    float limitRight = 10000.0f; ///< maximum world X coordinate visible in the viewport
    float limitBottom = -10000.0f; ///< minimum world Y coordinate visible in the viewport
    float limitTop = 10000.0f; ///< maximum world Y coordinate visible in the viewport
    float shakeMaxOffset = 16.0f; ///< maximum translational screen shake offset in world units at trauma 1
    float shakeMaxRotation = 0.05f; ///< maximum rotational screen shake offset in radians at trauma 1
    float shakeDecay = 1.5f; ///< trauma drained per second
    shared::EntityId followTarget = shared::kInvalidEntityId; ///< runtime target entity id to follow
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

/// runtime 2D collider component describing shape and trigger behavior
struct Collider2DComponent {
    shared::Collider2DShape shape = shared::Collider2DShape::Box; ///< collision shape type
    shared::Vec2 offset{0.0f, 0.0f}; ///< local offset from the entity transform origin
    shared::Vec2 size{1.0f, 1.0f}; ///< width and height when `shape` is `Box`
    float radius = 0.5f; ///< radius when `shape` is `Circle`
    bool isTrigger = false; ///< true for non-solid overlap/trigger volumes
    bool hasDebugColor = false; ///< when true, override global debug color with `debugColor`
    shared::Vec4 debugColor{0.25f, 0.85f, 0.55f, 1.0f}; ///< per-collider RGBA debug color override (0..1)
};

/// runtime 2D area component for non-solid overlap and trigger detection
struct Area2DComponent {
    bool monitoring = true; ///< detect overlapping bodies/areas entering this area
    bool monitorable = true; ///< allow other areas to detect this area
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this area exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this area monitors
};

/// runtime 2D character body component driven by script velocity and `moveAndSlide`
struct CharacterBody2DComponent {
    shared::CharacterBody2DMotionMode motionMode = shared::CharacterBody2DMotionMode::Grounded; ///< contact classification mode
    shared::Vec2 upDirection{0.0f, 1.0f}; ///< normalized world up direction for floor/ceiling detection
    float floorMaxAngle = 45.0f; ///< maximum surface angle in degrees considered walkable floor
    float floorSnapLength = 0.1f; ///< downward snap distance to keep grounded on slopes
    bool floorStopOnSlope = true; ///< prevent sliding down slopes when standing still
    bool slideOnCeiling = true; ///< slide along ceiling normals instead of stopping vertical motion
    float wallMinSlideAngle = 15.0f; ///< minimum angle in degrees for sliding along a wall
    float safeMargin = 0.005f; ///< skin margin separating the character from surfaces
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this body exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this body collides with
};

/// runtime 2D static body component for immovable solid world geometry
struct StaticBody2DComponent {
    float friction = 0.6f; ///< surface friction coefficient
    float restitution = 0.0f; ///< bounciness coefficient (0..1)
    shared::Vec2 constantLinearVelocity{0.0f, 0.0f}; ///< constant surface velocity on contact
    float constantAngularVelocity = 0.0f; ///< constant angular surface velocity in rad/s
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this body exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this body collides with
};

/// runtime 2D animatable (kinematic) body component moved by scripts or animation
struct AnimatableBody2DComponent {
    float friction = 0.6f; ///< surface friction coefficient
    float restitution = 0.0f; ///< bounciness coefficient (0..1)
    bool syncToPhysics = true; ///< push transform deltas into the physics world each step
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this body exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this body collides with
};

/// runtime 2D dynamic rigid body component simulated by forces, impulses, and gravity
struct RigidBody2DComponent {
    float gravityScale = 1.0f; ///< multiplier applied to world gravity
    float mass = 1.0f; ///< body mass density multiplier
    float linearDamping = 0.0f; ///< linear velocity damping factor
    float angularDamping = 0.0f; ///< angular velocity damping factor
    float friction = 0.3f; ///< surface friction coefficient
    float restitution = 0.0f; ///< bounciness coefficient (0..1)
    bool fixedRotation = false; ///< prevents angular rotation when true
    bool canSleep = true; ///< allow the body to sleep when at rest
    bool continuousCollision = false; ///< enable continuous collision detection (bullet mode)
    float inertia = 0.0f; ///< rotational inertia override (0 = auto-compute from shapes)
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this body exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this body collides with
};

/// runtime audio source component referencing a project-relative sound file
struct AudioSourceComponent {
    std::string audioPath; ///< project-relative path to an audio file
    float volume = 1.0f; ///< playback volume multiplier (0..1)
    float pitch = 1.0f; ///< playback pitch/speed multiplier
    bool loop = false; ///< repeat playback continuously when true
    bool playOnStart = false; ///< start playback automatically when the scene starts
};

/// runtime Lua script component referencing a project-relative `.lua` file
struct ScriptComponent {
    std::string scriptPath; ///< project-relative path to a `.lua` script file
    std::vector<shared::ScriptProperty> properties; ///< per-entity overrides for exported script properties
};

/// runtime component holding authored outgoing signal connections for an entity
struct SignalConnectionsComponent {
    std::vector<shared::SignalConnection> connections; ///< connections emitted by this entity
};

/// runtime 2D tilemap component referencing a project-relative Tiled map (`.tmx`)
struct TilemapComponent {
    std::string mapPath; ///< project-relative path to a `.tmx` map file
    float pixelsPerUnit = 0.0f; ///< map pixels per world unit (`0` = auto from map `tileWidth`)
    int baseLayer = 0; ///< starting draw order layer; tile layers offset from this
    bool generateCollision = true; ///< build static Box2D shapes from collision layers and tile shapes
    bool visible = true; ///< whether the tilemap is rendered
    shared::Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f}; ///< global color multiplier applied to all tiles
    shared::TextureFilterOverride textureFilter = shared::TextureFilterOverride::Inherit; ///< sampling filter override
};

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
struct ParticleEmitter2DComponent {
    bool emitting = true; ///< spawn new particles automatically when true
    bool oneShot = false; ///< stop emitting after a single burst or cycle
    bool localSpace = false; ///< simulate particles in emitter-local space when true
    int maxParticles = 256; ///< hard cap on simultaneous live particles
    float emissionRate = 20.0f; ///< particles spawned per second during continuous emission
    int burstCount = 0; ///< immediate particle count spawned on start/restart for bursts
    float lifetimeMin = 0.5f; ///< minimum particle lifetime in seconds
    float lifetimeMax = 1.0f; ///< maximum particle lifetime in seconds
    shared::Vec2 spawnOffset{0.0f, 0.0f}; ///< local offset from entity origin
    shared::Vec2 spawnArea{0.0f, 0.0f}; ///< box width and height centered at `spawnOffset`
    float directionAngle = 90.0f; ///< emission direction angle in degrees (90 = +Y up)
    float spreadAngle = 45.0f; ///< full cone spread angle in degrees around `directionAngle`
    float speedMin = 1.0f; ///< minimum initial speed in world units/sec
    float speedMax = 3.0f; ///< maximum initial speed in world units/sec
    shared::Vec2 gravity{0.0f, 0.0f}; ///< constant acceleration applied each step
    float damping = 0.0f; ///< linear velocity damping factor per second
    float rotationMin = 0.0f; ///< minimum initial particle rotation in degrees
    float rotationMax = 0.0f; ///< maximum initial particle rotation in degrees
    float angularVelocityMin = 0.0f; ///< minimum angular velocity in degrees/sec
    float angularVelocityMax = 0.0f; ///< maximum angular velocity in degrees/sec
    float sizeStart = 0.25f; ///< quad side length at spawn
    float sizeEnd = 0.0f; ///< quad side length at end of lifetime
    shared::Vec4 colorStart{1.0f, 1.0f, 1.0f, 1.0f}; ///< RGBA color at spawn (linear 0..1)
    shared::Vec4 colorEnd{1.0f, 1.0f, 1.0f, 0.0f}; ///< RGBA color at end of lifetime (linear 0..1)
    std::string texturePath; ///< project-relative texture path, or empty for a solid quad
    int layer = 0; ///< draw order sorting layer (lower draws first)
    bool additive = false; ///< use additive color blending when true

    std::vector<Particle2D> particles; ///< currently live particles
    float emitAccumulator = 0.0f; ///< fractional particle accumulator for continuous emission
    bool finishedEmitted = false; ///< tracks whether `"particles_finished"` already fired
    bool initialized = false; ///< true once the emitter PRNG has been seeded
    std::uint32_t rngState = 1u; ///< per-emitter xorshift32 state
};

/// runtime 2D radial point light component
struct PointLight2DComponent {
    shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; ///< light RGB color (linear 0..1)
    float intensity = 1.0f; ///< brightness multiplier
    float radius = 5.0f; ///< world-space attenuation radius
    float falloff = 1.0f; ///< radial attenuation exponent
    bool castShadows = false; ///< project stencil shadows from `LightOccluder2DComponent` entities
    bool enabled = true; ///< whether this light contributes to lighting
};

/// runtime 2D directional light component illuminating the entire scene uniformly
struct DirectionalLight2DComponent {
    shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; ///< light RGB color (linear 0..1)
    float intensity = 1.0f; ///< brightness multiplier
    bool enabled = true; ///< whether this light contributes to lighting
};

/// runtime 2D shadow caster shape used by shadow-casting point lights
struct LightOccluder2DComponent {
    shared::LightOccluder2DShape shape = shared::LightOccluder2DShape::Box; ///< occluder shape type
    shared::Vec2 offset{0.0f, 0.0f}; ///< local offset from entity origin
    shared::Vec2 size{1.0f, 1.0f}; ///< width and height when `shape` is `Box`
    float radius = 0.5f; ///< radius when `shape` is `Circle`
    std::vector<shared::Vec2> polygon; ///< local-space vertices when `shape` is `Polygon`
    bool closed = true; ///< connect last vertex back to first for `Polygon` shapes
    bool enabled = true; ///< whether this occluder casts shadows
};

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
    entt::entity createEntity(const std::string &name = {}, const shared::Transform &transform = {}, shared::EntityId parentId = shared::kInvalidEntityId);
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
                                  const shared::Transform &rootTransform = {},
                                  bool applyRootTransform = false,
                                  shared::EntityId parentId = shared::kInvalidEntityId);
    /// loads and resolves a `.kscene` prefab from disk and appends it into this scene
    SpawnResult instantiatePrefabFromFile(const std::string &path,
                                          const shared::Transform &rootTransform = {},
                                          bool applyRootTransform = false,
                                          shared::EntityId parentId = shared::kInvalidEntityId,
                                          std::string *outError = nullptr);
    /// loads and resolves a prefab through `resources` (preferring `.ksceneb` when packed) and appends it into this scene
    SpawnResult instantiatePrefabFromSource(const std::string &path,
                                            const ResourceManager &resources,
                                            const shared::Transform &rootTransform = {},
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
