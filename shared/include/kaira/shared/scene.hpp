// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/components.hpp>
#include <kaira/shared/math.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace kaira::shared
{

/// unique identifier for an entity within a `Scene`
using EntityId = std::uint64_t;
/// sentinel id representing no entity or no parent
inline constexpr EntityId kInvalidEntityId = 0;

/// 2D local transform (translation, rotation in radians, and scale)
struct Transform2D {
    Vec2 position{0.0f, 0.0f}; ///< local position in 2D space
    float rotation = 0.0f; ///< rotation angle in radians
    Vec2 scale{1.0f, 1.0f}; ///< local scale factor

    /// builds a 3x3 affine matrix representing this transform
    [[nodiscard]] Mat3 toMatrix() const
    {
        const float c = std::cos(rotation);
        const float s = std::sin(rotation);

        Mat3 mat(1.0f);
        mat[0][0] = c * scale.x;
        mat[0][1] = s * scale.x;
        mat[1][0] = -s * scale.y;
        mat[1][1] = c * scale.y;
        mat[2][0] = position.x;
        mat[2][1] = position.y;
        return mat;
    }

    /// decomposes a 2D affine matrix into local translation, rotation (radians), and scale
    [[nodiscard]] static Transform2D fromMatrix(const Mat3 &mat)
    {
        Transform2D result;
        result.position = {mat[2][0], mat[2][1]};
        const float scaleX = std::hypot(mat[0][0], mat[0][1]);
        const float scaleY = std::hypot(mat[1][0], mat[1][1]);
        const float det = mat[0][0] * mat[1][1] - mat[0][1] * mat[1][0];
        result.scale.x = scaleX;
        result.scale.y = (det < 0.0f) ? -scaleY : scaleY;
        result.rotation = (scaleX > 1e-6f) ? std::atan2(mat[0][1], mat[0][0]) : 0.0f;
        return result;
    }
};

/// persistent authored signal connection from an emitter entity to a target entity's script method
struct SignalConnection {
    std::string signal; ///< emitted signal name, e.g. `"body_entered"`
    EntityId target = kInvalidEntityId; ///< target entity whose script receives the call
    std::string method; ///< Lua function name invoked on the target entity
    bool oneShot = false; ///< automatically disconnect after the first emission when true
};

/// single entity in a `Scene` hierarchy
struct Entity {
    EntityId id = kInvalidEntityId; ///< unique id within its owning scene
    std::string name; ///< display name
    EntityId parent = kInvalidEntityId; ///< parent entity id, or `kInvalidEntityId` for root entities
    bool visible = true; ///< whether this entity and its subtree are rendered
    bool enabled = true; ///< whether this entity and its subtree are active at runtime
    Transform2D transform; ///< local 2D transform
    std::vector<ComponentData> components; ///< optional authored components attached to this entity
    std::vector<SignalConnection> signalConnections; ///< authored outgoing signal connections from this entity

    /// returns a pointer to the first component of type `T`, or `nullptr` if absent.
    /// note: invalidated by subsequent `setComponent()` or `removeComponent()` calls that reallocate `components`
    template<typename T>
    [[nodiscard]] T *getComponent()
    {
        for (auto &comp : components) {
            if (auto *ptr = std::get_if<T>(&comp)) {
                return ptr;
            }
        }
        return nullptr;
    }

    /// returns a const pointer to the first component of type `T`, or `nullptr` if absent.
    /// note: invalidated by subsequent `setComponent()` or `removeComponent()` calls that reallocate `components`
    template<typename T>
    [[nodiscard]] const T *getComponent() const
    {
        for (const auto &comp : components) {
            if (const auto *ptr = std::get_if<T>(&comp)) {
                return ptr;
            }
        }
        return nullptr;
    }

    /// returns true when a component of type `T` is attached
    template<typename T>
    [[nodiscard]] bool hasComponent() const
    {
        return getComponent<T>() != nullptr;
    }

    /// attaches or replaces the component of type `T` on this entity.
    /// note: adding a new component may reallocate `components` and invalidate previously returned component pointers
    template<typename T>
    T &setComponent(T value)
    {
        if (auto *existing = getComponent<T>()) {
            *existing = std::move(value);
            return *existing;
        }
        components.emplace_back(std::move(value));
        return std::get<T>(components.back());
    }

    /// removes the component of type `T` if present; returns true when removed
    template<typename T>
    bool removeComponent()
    {
        const auto it = std::find_if(components.begin(), components.end(), [](const ComponentData &comp) {
            return std::holds_alternative<T>(comp);
        });
        if (it == components.end()) {
            return false;
        }
        components.erase(it);
        return true;
    }
};

/// container of 2D entities and their parent/child relationships
class Scene
{
public:
    std::string name{"Untitled Scene"}; ///< scene display name
    bool lightingEnabled = false; ///< enable the 2D lightmap pass for this scene
    Vec4 ambientColor{0.15f, 0.15f, 0.2f, 1.0f}; ///< base ambient RGB color (linear 0..1)
    float ambientIntensity = 1.0f; ///< multiplier applied to `ambientColor`
    LightingQuality lightingQuality = LightingQuality::Quality; ///< lightmap resolution and precision preset
    std::vector<Entity> entities; ///< all entities stored in the scene

    /// creates a new entity and attaches it to `parent` if that entity exists.
    /// note: may reallocate `entities` and invalidate previously returned `Entity*`/`Entity&` handles; store `EntityId` across mutations
    Entity &createEntity(std::string entityName, EntityId parent = kInvalidEntityId)
    {
        Entity entity;
        entity.id = allocateId();
        entity.name = std::move(entityName);
        entity.parent = (parent != kInvalidEntityId && findEntity(parent) != nullptr) ? parent : kInvalidEntityId;
        entities.push_back(std::move(entity));
        return entities.back();
    }

    /// removes the entity and all of its descendants; returns false if `id` is not found
    bool removeEntity(EntityId id)
    {
        if (findEntity(id) == nullptr) {
            return false;
        }

        std::vector<EntityId> toRemove{id};
        for (std::size_t i = 0; i < toRemove.size(); ++i) {
            const EntityId current = toRemove[i];
            for (const auto &e : entities) {
                if (e.parent == current) {
                    toRemove.push_back(e.id);
                }
            }
        }

        std::erase_if(entities, [&toRemove](const Entity &e) {
            return std::find(toRemove.begin(), toRemove.end(), e.id) != toRemove.end();
        });
        return true;
    }

    /// reparents `id` under `newParent` (`kInvalidEntityId` for root); returns false if invalid or would create a cycle
    bool reparentEntity(EntityId id, EntityId newParent, bool keepWorldTransform = false)
    {
        if (id == kInvalidEntityId || id == newParent) {
            return false;
        }
        Entity *entity = findEntity(id);
        if (entity == nullptr) {
            return false;
        }
        if (newParent != kInvalidEntityId) {
            if (findEntity(newParent) == nullptr) {
                return false;
            }
            EntityId currentId = newParent;
            std::size_t remaining = entities.size();
            while (currentId != kInvalidEntityId && remaining > 0) {
                if (currentId == id) {
                    return false;
                }
                const Entity *ancestor = findEntity(currentId);
                if (ancestor == nullptr) {
                    break;
                }
                currentId = ancestor->parent;
                --remaining;
            }
        }
        if (keepWorldTransform && entity->parent != newParent) {
            const Mat3 oldWorld = worldMatrix(id);
            const Mat3 newParentWorld = (newParent != kInvalidEntityId) ? worldMatrix(newParent) : Mat3(1.0f);
            if (std::abs(glm::determinant(newParentWorld)) > 1e-8f) {
                entity->transform = Transform2D::fromMatrix(glm::inverse(newParentWorld) * oldWorld);
            }
        }
        entity->parent = newParent;
        return true;
    }

    /// moves `id` to `newParent` and places it before `beforeId` (or at the end when `beforeId` is invalid)
    bool moveEntity(EntityId id, EntityId newParent, EntityId beforeId = kInvalidEntityId, bool keepWorldTransform = false)
    {
        if (!reparentEntity(id, newParent, keepWorldTransform)) {
            return false;
        }
        if (id == beforeId) {
            return true;
        }

        auto srcIt = std::find_if(entities.begin(), entities.end(), [id](const Entity &e) {
            return e.id == id;
        });
        if (srcIt == entities.end()) {
            return false;
        }

        Entity moved = std::move(*srcIt);
        entities.erase(srcIt);

        if (beforeId != kInvalidEntityId) {
            auto dstIt = std::find_if(entities.begin(), entities.end(), [beforeId](const Entity &e) {
                return e.id == beforeId;
            });
            if (dstIt != entities.end()) {
                entities.insert(dstIt, std::move(moved));
                return true;
            }
        }

        entities.push_back(std::move(moved));
        return true;
    }

    /// returns a pointer to the entity with `id`, or `nullptr` if absent.
    /// note: invalidated by `createEntity()`, `removeEntity()`, `moveEntity()`, or `clear()`; store `EntityId` across mutations
    [[nodiscard]] Entity *findEntity(EntityId id)
    {
        for (auto &e : entities) {
            if (e.id == id) {
                return &e;
            }
        }
        return nullptr;
    }

    /// returns a const pointer to the entity with `id`, or `nullptr` if absent.
    /// note: invalidated by `createEntity()`, `removeEntity()`, `moveEntity()`, or `clear()`; store `EntityId` across mutations
    [[nodiscard]] const Entity *findEntity(EntityId id) const
    {
        for (const auto &e : entities) {
            if (e.id == id) {
                return &e;
            }
        }
        return nullptr;
    }

    /// computes the world-space 3x3 transform matrix for `id`, or identity if not found
    [[nodiscard]] Mat3 worldMatrix(EntityId id) const
    {
        Mat3 result(1.0f);
        EntityId currentId = id;
        // guard against accidental parent cycles in serialized or edited scenes
        std::size_t remaining = entities.size();
        while (currentId != kInvalidEntityId && remaining > 0) {
            const Entity *entity = findEntity(currentId);
            if (entity == nullptr) {
                break;
            }
            result = entity->transform.toMatrix() * result;
            currentId = entity->parent;
            --remaining;
        }
        return result;
    }

    /// resets the scene name, removes all entities, and resets id allocation
    void clear()
    {
        name = "Untitled Scene";
        lightingEnabled = false;
        ambientColor = {0.15f, 0.15f, 0.2f, 1.0f};
        ambientIntensity = 1.0f;
        lightingQuality = LightingQuality::Quality;
        entities.clear();
        m_nextId = 1;
    }

    /// advances the internal id counter past the highest entity id currently present
    void syncNextId()
    {
        EntityId maxId = 0;
        for (const auto &e : entities) {
            if (e.id > maxId) {
                maxId = e.id;
            }
        }
        m_nextId = maxId + 1;
    }

private:
    EntityId allocateId()
    {
        return m_nextId++;
    }

    EntityId m_nextId = 1;
};

} // namespace kaira::shared
