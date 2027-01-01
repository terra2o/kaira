// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/math.hpp>

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace kaira::shared
{

/// supported scalar and vector values for custom sprite fragment shader parameters
using SpriteShaderValue = std::variant<float, Vec2, Vec4>;

/// single named parameter passed to a custom sprite fragment shader
struct SpriteShaderParam {
    std::string name; ///< parameter identifier
    SpriteShaderValue value; ///< packed parameter value (`float`, `Vec2`, or `Vec4`)
};

/// pixel-space sub-rectangle inside a sprite sheet or texture atlas
struct SpriteAtlasRegion {
    float x = 0.0f; ///< left offset in pixels from the top-left corner of the texture
    float y = 0.0f; ///< top offset in pixels from the top-left corner of the texture
    float width = 0.0f; ///< region width in pixels (`<= 0` uses the full texture)
    float height = 0.0f; ///< region height in pixels (`<= 0` uses the full texture)
};

/// authored 2D sprite component describing visual appearance and layering
struct SpriteComponent {
    std::string texturePath; ///< project-relative texture path, or empty for a solid quad
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; ///< tint or fill color (RGBA, linear 0..1)
    Vec2 size{1.0f, 1.0f}; ///< base world-space quad dimensions before entity scale
    int layer = 0; ///< draw order sorting layer (lower draws first)
    bool flipX = false; ///< mirror horizontally when true
    bool flipY = false; ///< mirror vertically when true
    bool visible = true; ///< whether the sprite is rendered
    std::string shaderPath; ///< project-relative SPIR-V fragment shader path, or empty for the default sprite shader
    std::vector<SpriteShaderParam> shaderParams; ///< optional parameters packed into fragment push constants
    bool useAtlas = false; ///< sample only `atlasRegion` from the texture when true
    SpriteAtlasRegion atlasRegion{}; ///< pixel-space sub-rectangle when `useAtlas` is true
};

/// single named frame-range clip inside an `AnimatedSprite2DComponent`
struct SpriteAnimationClip {
    std::string name; ///< clip identifier, e.g. `"idle"` or `"run"`
    int startFrame = 0; ///< 0-based row-major start frame index
    int endFrame = 0; ///< 0-based inclusive end frame index
    float fps = 12.0f; ///< playback speed in frames per second
    bool loop = true; ///< wrap back to `startFrame` after `endFrame` when true
};

/// authored sprite sheet flipbook animation component driving a sibling `SpriteComponent`
struct AnimatedSprite2DComponent {
    int columns = 1; ///< horizontal frame count in the sprite sheet
    int rows = 1; ///< vertical frame count in the sprite sheet
    std::string defaultClip; ///< clip started automatically when playback begins
    bool autoplay = true; ///< start `defaultClip` automatically on scene load
    std::vector<SpriteAnimationClip> clips; ///< named animation clips
};

/// authored 2D orthographic camera component
struct Camera2DComponent {
    float zoom = 1.0f; ///< zoom factor (> 1 zooms in, < 1 zooms out)
    float nearPlane = -1.0f; ///< near clipping plane distance
    float farPlane = 1.0f; ///< far clipping plane distance
    bool primary = false; ///< marks the active scene camera when true
    bool ignoreRotation = false; ///< keep upright even when a parent entity rotates
    bool positionSmoothingEnabled = false; ///< interpolate camera position exponentially each frame
    float positionSmoothingSpeed = 5.0f; ///< exponential smoothing rate (higher snaps faster)
    Vec2 followOffset{0.0f, 0.0f}; ///< world-space offset applied to the follow target position
    bool limitsEnabled = false; ///< clamp visible viewport edges inside the world-space limit rect
    float limitLeft = -10000.0f; ///< minimum world X coordinate visible in the viewport
    float limitRight = 10000.0f; ///< maximum world X coordinate visible in the viewport
    float limitBottom = -10000.0f; ///< minimum world Y coordinate visible in the viewport
    float limitTop = 10000.0f; ///< maximum world Y coordinate visible in the viewport
    float shakeMaxOffset = 16.0f; ///< maximum translational screen shake offset in world units at trauma 1
    float shakeMaxRotation = 0.05f; ///< maximum rotational screen shake offset in radians at trauma 1
    float shakeDecay = 1.5f; ///< trauma drained per second
    std::uint64_t followTarget = 0; ///< authored entity id to follow (`0` = none)
};

/// supported geometric shapes for a 2D collider
enum class Collider2DShape {
    Box, ///< axis-aligned box in local entity space
    Circle, ///< circle in local entity space
};

/// authored 2D collider component describing shape and trigger behavior
struct Collider2DComponent {
    Collider2DShape shape = Collider2DShape::Box; ///< collision shape type
    Vec2 offset{0.0f, 0.0f}; ///< local offset from the entity transform origin
    Vec2 size{1.0f, 1.0f}; ///< width and height when `shape` is `Box`
    float radius = 0.5f; ///< radius when `shape` is `Circle`
    bool isTrigger = false; ///< true for non-solid overlap/trigger volumes
    bool hasDebugColor = false; ///< when true, override global debug color with `debugColor`
    Vec4 debugColor{0.25f, 0.85f, 0.55f, 1.0f}; ///< per-collider RGBA debug color override (0..1)
};

/// authored 2D static body component for immovable solid world geometry
struct StaticBody2DComponent {
    float friction = 0.6f; ///< surface friction coefficient
    float restitution = 0.0f; ///< bounciness coefficient (0..1)
    Vec2 constantLinearVelocity{0.0f, 0.0f}; ///< constant surface velocity applied on contact (conveyors)
    float constantAngularVelocity = 0.0f; ///< constant angular surface velocity in rad/s
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this body exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this body collides with
};

/// authored 2D animatable (kinematic) body component moved by scripts or animation
struct AnimatableBody2DComponent {
    float friction = 0.6f; ///< surface friction coefficient
    float restitution = 0.0f; ///< bounciness coefficient (0..1)
    bool syncToPhysics = true; ///< push transform deltas into the physics world each step
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this body exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this body collides with
};

/// authored 2D area component for non-solid overlap and trigger detection
struct Area2DComponent {
    bool monitoring = true; ///< detect overlapping bodies/areas entering this area
    bool monitorable = true; ///< allow other areas to detect this area
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this area exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this area monitors
};

/// motion behavior mode for a 2D character body
enum class CharacterBody2DMotionMode {
    Grounded, ///< classifies contacts into floor, wall, and ceiling relative to `upDirection`
    Floating, ///< treats all contacts as walls (top-down / space movement)
};

/// authored 2D character body component driven by script velocity and `moveAndSlide`
struct CharacterBody2DComponent {
    CharacterBody2DMotionMode motionMode = CharacterBody2DMotionMode::Grounded; ///< contact classification mode
    Vec2 upDirection{0.0f, 1.0f}; ///< normalized world up direction for floor/ceiling detection
    float floorMaxAngle = 45.0f; ///< maximum surface angle in degrees considered walkable floor
    float floorSnapLength = 0.1f; ///< downward snap distance to keep grounded on slopes
    bool floorStopOnSlope = true; ///< prevent sliding down slopes when standing still
    bool slideOnCeiling = true; ///< slide along ceiling normals instead of stopping vertical motion
    float wallMinSlideAngle = 15.0f; ///< minimum angle in degrees for sliding along a wall
    float safeMargin = 0.005f; ///< skin margin separating the character from surfaces
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this body exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this body collides with
};

/// authored 2D dynamic rigid body component simulated by forces, impulses, and gravity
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

/// authored audio source component referencing a project-relative sound file
struct AudioSourceComponent {
    std::string audioPath; ///< project-relative path to an audio file
    float volume = 1.0f; ///< playback volume multiplier (0..1)
    float pitch = 1.0f; ///< playback pitch/speed multiplier
    bool loop = false; ///< repeat playback continuously when true
    bool playOnStart = false; ///< start playback automatically when the scene starts
};

/// supported value types for per-instance property overrides and exported script properties
using OverrideValue = std::variant<bool, int, float, Vec2, Vec4, std::string>;

/// interpolation mode used between consecutive keyframes on a property animation track
enum class PropertyAnimationInterpolation {
    Step, ///< hold the previous keyframe value until the next keyframe time
    Linear, ///< linearly interpolate numeric values (`float`, `Vec2`, `Vec4`); hold others
};

/// single timestamped keyframe on a property animation track
struct PropertyKeyframe {
    float time = 0.0f; ///< time offset in seconds from the start of the clip
    OverrideValue value; ///< authored value at this keyframe
};

/// single animated property track inside a `PropertyAnimationClip`
struct PropertyAnimationTrack {
    std::uint64_t targetEntityId = 0; ///< target entity id in the scene (`0` = owning entity)
    std::string propertyPath; ///< dotted property key, e.g. `"pos"`, `"sprite.color"`, or `"script.speed"`
    PropertyAnimationInterpolation interpolation = PropertyAnimationInterpolation::Linear; ///< interpolation mode
    std::vector<PropertyKeyframe> keyframes; ///< keyframes sorted by ascending `time`
};

/// named property animation clip containing one or more tracks
struct PropertyAnimationClip {
    std::string name; ///< clip identifier, e.g. `"open"` or `"flash"`
    float duration = 1.0f; ///< clip duration in seconds
    bool loop = false; ///< wrap playback back to `0` at `duration` when true
    float speed = 1.0f; ///< default playback speed multiplier for this clip
    std::vector<PropertyAnimationTrack> tracks; ///< property tracks evaluated during playback
};

/// authored property animation player component driving transforms, sprites, and script properties
struct AnimationPlayerComponent {
    std::string defaultClip; ///< clip started automatically when `autoplay` is enabled
    bool autoplay = false; ///< start `defaultClip` automatically on scene load
    std::vector<PropertyAnimationClip> clips; ///< named property animation clips
};

/// single overridden exported property stored on a `ScriptComponent`
struct ScriptProperty {
    std::string name; ///< exported property name matching a key in the script's `exports` table
    OverrideValue value; ///< overridden value applied at runtime instead of the script default
};

/// authored Lua script component referencing a project-relative script file
struct ScriptComponent {
    std::string scriptPath; ///< project-relative path to a `.lua` script file
    std::vector<ScriptProperty> properties; ///< per-entity overrides for exported script properties
};

/// per-tilemap override for texture sampling filter
enum class TextureFilterOverride {
    Inherit, ///< use the project's default texture filter
    Linear, ///< smooth bilinear filtering
    Nearest, ///< crisp pixel-art nearest-neighbor filtering
};

/// authored 2D tilemap component referencing a project-relative Tiled map (`.tmx`)
struct TilemapComponent {
    std::string mapPath; ///< project-relative path to a `.tmx` map file
    float pixelsPerUnit = 0.0f; ///< map pixels per world unit (`0` = auto from map `tileWidth`, 1 tile = 1 unit)
    int baseLayer = 0; ///< starting draw order layer; tile layers offset from this
    bool generateCollision = true; ///< build static Box2D shapes from collision layers and tile shapes
    bool visible = true; ///< whether the tilemap is rendered
    Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f}; ///< global color multiplier applied to all tiles
    TextureFilterOverride textureFilter = TextureFilterOverride::Inherit; ///< sampling filter override
};

/// authored 2D CPU particle emitter component rendered through the sprite batch
struct ParticleEmitter2DComponent {
    bool emitting = true; ///< spawn new particles automatically when true
    bool oneShot = false; ///< stop emitting after a single burst or cycle
    bool localSpace = false; ///< simulate particles in emitter-local space when true
    int maxParticles = 256; ///< hard cap on simultaneous live particles
    float emissionRate = 20.0f; ///< particles spawned per second during continuous emission
    int burstCount = 0; ///< immediate particle count spawned on start/restart for bursts
    float lifetimeMin = 0.5f; ///< minimum particle lifetime in seconds
    float lifetimeMax = 1.0f; ///< maximum particle lifetime in seconds
    Vec2 spawnOffset{0.0f, 0.0f}; ///< local offset from entity origin
    Vec2 spawnArea{0.0f, 0.0f}; ///< box width and height centered at `spawnOffset`
    float directionAngle = 90.0f; ///< emission direction angle in degrees (90 = +Y up)
    float spreadAngle = 45.0f; ///< full cone spread angle in degrees around `directionAngle`
    float speedMin = 1.0f; ///< minimum initial speed in world units/sec
    float speedMax = 3.0f; ///< maximum initial speed in world units/sec
    Vec2 gravity{0.0f, 0.0f}; ///< constant acceleration applied each step
    float damping = 0.0f; ///< linear velocity damping factor per second
    float rotationMin = 0.0f; ///< minimum initial particle rotation in degrees
    float rotationMax = 0.0f; ///< maximum initial particle rotation in degrees
    float angularVelocityMin = 0.0f; ///< minimum angular velocity in degrees/sec
    float angularVelocityMax = 0.0f; ///< maximum angular velocity in degrees/sec
    float sizeStart = 0.25f; ///< quad side length at spawn
    float sizeEnd = 0.0f; ///< quad side length at end of lifetime
    Vec4 colorStart{1.0f, 1.0f, 1.0f, 1.0f}; ///< RGBA color at spawn (linear 0..1)
    Vec4 colorEnd{1.0f, 1.0f, 1.0f, 0.0f}; ///< RGBA color at end of lifetime (linear 0..1)
    std::string texturePath; ///< project-relative texture path, or empty for a solid quad
    int layer = 0; ///< draw order sorting layer (lower draws first)
    bool additive = false; ///< use additive color blending when true
};

/// authored 2D radial point light component
struct PointLight2DComponent {
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; ///< light RGB color (linear 0..1)
    float intensity = 1.0f; ///< brightness multiplier
    float radius = 5.0f; ///< world-space attenuation radius
    float falloff = 1.0f; ///< radial attenuation exponent
    bool castShadows = false; ///< project stencil shadows from `LightOccluder2DComponent` entities
    bool enabled = true; ///< whether this light contributes to lighting
};

/// authored 2D directional light component illuminating the entire scene uniformly
struct DirectionalLight2DComponent {
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; ///< light RGB color (linear 0..1)
    float intensity = 1.0f; ///< brightness multiplier
    bool enabled = true; ///< whether this light contributes to lighting
};

/// supported geometric shapes for a 2D shadow occluder
enum class LightOccluder2DShape {
    Box, ///< axis-aligned box in local entity space
    Circle, ///< circle approximated as a polygon in local entity space
    Polygon, ///< arbitrary vertex list in local entity space
};

/// authored 2D lighting quality and resolution preset
enum class LightingQuality {
    Performance, ///< half-resolution lightmap using `R8G8B8A8_UNORM`
    Quality, ///< full-resolution lightmap using `R16G16B16A16_SFLOAT` (`R8G8B8A8_UNORM` fallback)
};

/// authored 2D shadow caster shape used by shadow-casting point lights
struct LightOccluder2DComponent {
    LightOccluder2DShape shape = LightOccluder2DShape::Box; ///< occluder shape type
    Vec2 offset{0.0f, 0.0f}; ///< local offset from entity origin
    Vec2 size{1.0f, 1.0f}; ///< width and height when `shape` is `Box`
    float radius = 0.5f; ///< radius when `shape` is `Circle`
    std::vector<Vec2> polygon; ///< local-space vertices when `shape` is `Polygon`
    bool closed = true; ///< connect last vertex back to first for `Polygon` shapes
    bool enabled = true; ///< whether this occluder casts shadows
};

/// tagged union of components allowed in `EntityOverride::addedComponents` (excludes `SceneInstanceComponent`)
using OverrideComponentData = std::variant<SpriteComponent,
                                           AnimatedSprite2DComponent,
                                           AnimationPlayerComponent,
                                           Camera2DComponent,
                                           Collider2DComponent,
                                           Area2DComponent,
                                           StaticBody2DComponent,
                                           AnimatableBody2DComponent,
                                           CharacterBody2DComponent,
                                           RigidBody2DComponent,
                                           AudioSourceComponent,
                                           ScriptComponent,
                                           TilemapComponent,
                                           ParticleEmitter2DComponent,
                                           PointLight2DComponent,
                                           DirectionalLight2DComponent,
                                           LightOccluder2DComponent>;

/// single overridden property on an entity inside an instanced scene
struct PropertyOverride {
    std::string property; ///< dotted property key, e.g. `"pos"` or `"sprite.color"`
    OverrideValue value; ///< replacement value applied during scene resolution
};

/// collection of property and structural overrides targeting one entity inside a `SceneInstanceComponent`
struct EntityOverride {
    std::vector<std::uint64_t> targetPath; ///< chain of local entity ids from the sub-scene root to the target
    std::vector<PropertyOverride> properties; ///< property overrides applied to the target entity
    std::vector<std::string> removedComponents; ///< snake_case component type names removed from the target entity
    std::vector<OverrideComponentData> addedComponents; ///< components attached or replaced on the target entity
};

/// references another `.kscene` file to instantiate under this entity with optional overrides
struct SceneInstanceComponent {
    std::string scenePath; ///< project-relative path to the referenced `.kscene` file
    std::vector<EntityOverride> overrides; ///< per-instance overrides applied after expanding the sub-scene
};

/// tagged union of all authored optional components stored on a `shared::Entity`
using ComponentData = std::variant<SpriteComponent,
                                   AnimatedSprite2DComponent,
                                   AnimationPlayerComponent,
                                   Camera2DComponent,
                                   Collider2DComponent,
                                   Area2DComponent,
                                   StaticBody2DComponent,
                                   AnimatableBody2DComponent,
                                   CharacterBody2DComponent,
                                   RigidBody2DComponent,
                                   AudioSourceComponent,
                                   ScriptComponent,
                                   SceneInstanceComponent,
                                   TilemapComponent,
                                   ParticleEmitter2DComponent,
                                   PointLight2DComponent,
                                   DirectionalLight2DComponent,
                                   LightOccluder2DComponent>;

} // namespace kaira::shared
