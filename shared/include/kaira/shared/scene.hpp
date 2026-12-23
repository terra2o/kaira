// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/math.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace kaira::shared
{

using EntityId = std::uint64_t;
inline constexpr EntityId kInvalidEntityId = 0;

struct Transform
{
    Vec2 position{0.0f, 0.0f};
    float rotation = 0.0f; // radians
    Vec2 scale{1.0f, 1.0f};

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
};

struct Entity
{
    EntityId id = kInvalidEntityId;
    std::string name;
    EntityId parent = kInvalidEntityId;
    Transform transform;
};

class Scene
{
public:
    std::string name{"Untitled Scene"};
    std::vector<Entity> entities;

    Entity &createEntity(std::string entityName, EntityId parent = kInvalidEntityId)
    {
        Entity entity;
        entity.id = allocateId();
        entity.name = std::move(entityName);
        entity.parent = (parent != kInvalidEntityId && findEntity(parent) != nullptr) ? parent : kInvalidEntityId;
        entities.push_back(std::move(entity));
        return entities.back();
    }

    // removes the entity and all of its descendants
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

    [[nodiscard]] Entity *findEntity(EntityId id)
    {
        for (auto &e : entities) {
            if (e.id == id) {
                return &e;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const Entity *findEntity(EntityId id) const
    {
        for (const auto &e : entities) {
            if (e.id == id) {
                return &e;
            }
        }
        return nullptr;
    }

    void clear()
    {
        name = "Untitled Scene";
        entities.clear();
        m_nextId = 1;
    }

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
