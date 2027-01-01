// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/components.hpp"
#include "kaira/shared/math.hpp"
#include "kaira/shared/scene.hpp"
#include "kaira/shared/tilemap.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace kaira::runtime
{

class ResourceManager;
class RuntimeScene;

/// simulation type for a 2D physics body
enum class BodyType2D {
    Static, ///< zero mass, zero velocity, immovable geometry
    Kinematic, ///< zero mass, non-zero velocity driven by gameplay code
    Dynamic, ///< positive mass, responds to forces, gravity, and collisions
};

/// surface properties and collision filtering applied to a 2D collider shape
struct PhysicsMaterial2D {
    float density = 1.0f; ///< mass density in kg/m^2 for dynamic bodies
    float friction = 0.6f; ///< coulomb friction coefficient
    float restitution = 0.0f; ///< bounciness factor in [0, 1]
    std::uint32_t collisionLayer = 1u; ///< bitmask of layers this shape exists on
    std::uint32_t collisionMask = 1u; ///< bitmask of layers this shape collides with
};

/// event payload emitted when two solid shapes begin or end contact, or overlap a sensor
struct CollisionEvent2D {
    shared::EntityId entityA = shared::kInvalidEntityId; ///< first entity in the pair
    shared::EntityId entityB = shared::kInvalidEntityId; ///< second entity in the pair
    shared::Vec2 normal{0.0f, 0.0f}; ///< contact normal pointing from A toward B (solid begin events)
    shared::Vec2 point{0.0f, 0.0f}; ///< world-space contact point when available
    bool isSensor = false; ///< true for sensor/trigger overlap events
    bool isBegin = true; ///< true on contact/overlap begin, false on end
};

/// result returned by a closest-hit 2D raycast query
struct RaycastHit2D {
    bool hit = false; ///< true when the ray intersected a shape
    shared::EntityId entity = shared::kInvalidEntityId; ///< hit entity id
    shared::Vec2 point{0.0f, 0.0f}; ///< world-space hit point
    shared::Vec2 normal{0.0f, 0.0f}; ///< world-space surface normal at the hit point
    float fraction = 1.0f; ///< normalized distance along the ray in [0, 1]
};

/// result returned by `PhysicsWorld2D::moveAndSlide`
struct CharacterMoveResult2D {
    shared::Vec2 position{0.0f, 0.0f}; ///< resulting world-space position
    shared::Vec2 velocity{0.0f, 0.0f}; ///< remaining velocity after sliding along contacts
    bool onFloor = false; ///< true when a walkable floor contact occurred
    bool onWall = false; ///< true when a wall contact occurred
    bool onCeiling = false; ///< true when a ceiling contact occurred
    shared::Vec2 floorNormal{0.0f, 0.0f}; ///< world-space normal of the last floor contact
    shared::Vec2 wallNormal{0.0f, 0.0f}; ///< world-space normal of the last wall contact
    shared::Vec2 ceilingNormal{0.0f, 0.0f}; ///< world-space normal of the last ceiling contact
};

/// appearance and filtering options for collision debug visualization
struct CollisionDebugOptions {
    bool enabled = false; ///< master toggle for debug collision drawing
    bool drawFill = true; ///< draw translucent fills inside shapes
    bool drawOutlines = true; ///< draw shape outlines
    bool drawTilemapCollisions = true; ///< include static tilemap collision bodies
    float lineThicknessPx = 1.5f; ///< outline thickness in screen pixels
    float fillAlpha = 0.2f; ///< opacity multiplier applied to shape fills (0..1)
    shared::Vec4 staticBodyColor{0.25f, 0.85f, 0.55f, 1.0f}; ///< color for static bodies
    shared::Vec4 dynamicBodyColor{1.0f, 0.62f, 0.2f, 1.0f}; ///< color for dynamic bodies
    shared::Vec4 kinematicBodyColor{0.35f, 0.68f, 1.0f, 1.0f}; ///< color for kinematic bodies
    shared::Vec4 triggerColor{0.95f, 0.35f, 0.82f, 1.0f}; ///< color for trigger/sensor shapes
    shared::Vec4 tilemapColor{0.2f, 0.78f, 0.82f, 1.0f}; ///< color for tilemap collision shapes
};

/// renderer-agnostic callback sink receiving world-space collision debug primitives
struct CollisionDebugDrawSink {
    /// draws a line segment between `start` and `end`
    std::function<void(shared::Vec2 start, shared::Vec2 end, shared::Vec4 color)> drawLine;
    /// draws a filled convex polygon in world space
    std::function<void(std::span<const shared::Vec2> vertices, shared::Vec4 color)> drawFilledPolygon;
    /// draws a circle outline in world space
    std::function<void(shared::Vec2 center, float radius, shared::Vec4 color)> drawCircleOutline;
    /// draws a filled circle in world space
    std::function<void(shared::Vec2 center, float radius, shared::Vec4 color)> drawFilledCircle;
};

/// 2D physics world backed by Box2D v3 (no Box2D types exposed in this header)
class PhysicsWorld2D
{
public:
    using ContactCallback = std::function<void(const CollisionEvent2D &event)>;

    PhysicsWorld2D();
    ~PhysicsWorld2D();

    PhysicsWorld2D(const PhysicsWorld2D &) = delete;
    PhysicsWorld2D &operator=(const PhysicsWorld2D &) = delete;

    /// creates the underlying physics world with the given gravity vector (m/s^2)
    bool init(shared::Vec2 gravity = {0.0f, -9.81f});
    /// destroys the physics world and releases all bodies and shapes
    void shutdown();
    /// returns true when the world is initialized
    [[nodiscard]] bool isInitialized() const;

    /// sets world gravity in m/s^2
    void setGravity(shared::Vec2 gravity);
    /// returns current world gravity in m/s^2
    [[nodiscard]] shared::Vec2 gravity() const;

    /// advances the simulation by `deltaTime` seconds (`float` to match Box2D) and dispatches queued contact/sensor events
    void step(float deltaTime, int subStepCount = 4);

    /// creates or replaces a body for `entityId` using the given transform and collider
    bool createBodyForEntity(shared::EntityId entityId,
                             const shared::Transform2D &transform,
                             const shared::Collider2DComponent &collider,
                             BodyType2D bodyType = BodyType2D::Static,
                             const PhysicsMaterial2D &material = {});
    /// creates or replaces a sensor-only body for `entityId` using the given transform, area, and optional collider
    bool createBodyForEntity(shared::EntityId entityId,
                             const shared::Transform2D &transform,
                             const shared::Area2DComponent &area,
                             const shared::Collider2DComponent *collider = nullptr);
    /// creates or replaces a kinematic query-backed body for `entityId` using the given transform, character body, and optional collider
    bool createBodyForEntity(shared::EntityId entityId,
                             const shared::Transform2D &transform,
                             const shared::CharacterBody2DComponent &characterBody,
                             const shared::Collider2DComponent *collider = nullptr);
    /// creates or replaces a static body for `entityId` using the given transform, static body, and optional collider
    bool createBodyForEntity(shared::EntityId entityId,
                             const shared::Transform2D &transform,
                             const shared::StaticBody2DComponent &staticBody,
                             const shared::Collider2DComponent *collider = nullptr);
    /// creates or replaces a kinematic body for `entityId` using the given transform, animatable body, and optional collider
    bool createBodyForEntity(shared::EntityId entityId,
                             const shared::Transform2D &transform,
                             const shared::AnimatableBody2DComponent &animatableBody,
                             const shared::Collider2DComponent *collider = nullptr);
    /// creates or replaces a dynamic body for `entityId` using the given transform, rigid body, and optional collider
    bool createBodyForEntity(shared::EntityId entityId,
                             const shared::Transform2D &transform,
                             const shared::RigidBody2DComponent &rigidBody,
                             const shared::Collider2DComponent *collider = nullptr);
    /// creates or replaces a static body for `entityId` from collision layers and tile collision shapes in `tilemap`,
    /// merging adjacent axis-aligned boxes to avoid internal seams; vertical wall segments on generated boundary loops
    /// use zero friction to prevent dynamic bodies from sticking while pressing into walls
    bool createTilemapBody(shared::EntityId entityId, const shared::Transform2D &transform, const shared::TilemapData &tilemap, float pixelsPerUnit = 0.0f);
    /// removes the physics body associated with `entityId`, if present
    void destroyBodyForEntity(shared::EntityId entityId);
    /// returns true when `entityId` has an active physics body
    [[nodiscard]] bool hasBody(shared::EntityId entityId) const;
    /// removes all physics bodies from the world
    void clearBodies();

    /// creates bodies for entities in `scene`, including tilemap colliders when `resources` is provided
    void syncFromScene(const RuntimeScene &scene, ResourceManager *resources = nullptr);
    /// creates bodies and attaches child colliders for a subset of entities without clearing existing bodies
    void syncEntitiesFromScene(const RuntimeScene &scene, std::span<const shared::EntityId> entityIds, ResourceManager *resources = nullptr);
    /// pushes transforms from `AnimatableBody2DComponent` (with `syncToPhysics`) and `Area2DComponent` entities into their Box2D bodies
    void syncAnimatableBodies(const RuntimeScene &scene);
    /// writes simulated body positions and rotations back into `scene` transforms
    void syncToScene(RuntimeScene &scene) const;

    /// sets the world-space position and rotation (radians) of an existing physics body
    void setBodyTransform(shared::EntityId entityId, shared::Vec2 position, float rotation);

    /// sets the linear velocity of `entityId` if it has a body
    void setLinearVelocity(shared::EntityId entityId, shared::Vec2 velocity);
    /// returns the linear velocity of `entityId`, or `{0, 0}` if absent
    [[nodiscard]] shared::Vec2 linearVelocity(shared::EntityId entityId) const;
    /// sets the angular velocity of `entityId` in rad/s if it has a body
    void setAngularVelocity(shared::EntityId entityId, float angularVelocity);
    /// returns the angular velocity of `entityId` in rad/s, or `0` if absent
    [[nodiscard]] float angularVelocity(shared::EntityId entityId) const;
    /// applies a continuous force at the body's center of mass
    void applyForce(shared::EntityId entityId, shared::Vec2 force, bool wake = true);
    /// applies an instantaneous linear impulse at the body's center of mass
    void applyImpulse(shared::EntityId entityId, shared::Vec2 impulse, bool wake = true);
    /// applies a rotational torque in N*m
    void applyTorque(shared::EntityId entityId, float torque, bool wake = true);
    /// sweeps a character body along `velocity * deltaTime` with iterative sliding and floor/wall/ceiling classification
    [[nodiscard]] CharacterMoveResult2D
    moveAndSlide(shared::EntityId entityId, shared::Vec2 velocity, float deltaTime, const shared::CharacterBody2DComponent &config, int maxSlides = 4);

    /// casts a ray from `origin` along `translation` and returns the closest hit
    [[nodiscard]] RaycastHit2D raycastClosest(shared::Vec2 origin, shared::Vec2 translation) const;
    /// returns true when `entityId` has solid ground within `extraDistance` below its collider bounds
    [[nodiscard]] bool isGrounded(shared::EntityId entityId, float extraDistance = 0.1f, float maxSlopeDegrees = 60.0f) const;
    /// returns all entity ids whose shapes overlap the given world-space AABB
    [[nodiscard]] std::vector<shared::EntityId> overlapAabb(shared::Vec2 minCorner, shared::Vec2 maxCorner) const;

    /// emits world-space debug primitives for all active physics shapes into `sink`
    void debugDraw(const CollisionDebugDrawSink &sink, const CollisionDebugOptions &options) const;

    /// registers the callback invoked when two solid shapes begin touching
    void setContactBeginCallback(ContactCallback callback);
    /// registers the callback invoked when two solid shapes stop touching
    void setContactEndCallback(ContactCallback callback);
    /// registers the callback invoked when a shape enters a sensor/trigger volume
    void setSensorBeginCallback(ContactCallback callback);
    /// registers the callback invoked when a shape leaves a sensor/trigger volume
    void setSensorEndCallback(ContactCallback callback);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kaira::runtime
