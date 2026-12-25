// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/runtime_scene.hpp"

#include "kaira/shared/scene_serializer.hpp"

namespace kaira::runtime
{

bool RuntimeScene::instantiate(const shared::Scene &scene)
{
    clear();
    m_name = scene.name;

    // pass 1: create every entity and populate the id lookup map so order never matters
    for (const auto &src : scene.entities) {
        if (src.id == shared::kInvalidEntityId) {
            continue;
        }
        if (m_idToEntity.contains(src.id)) {
            continue;
        }
        const entt::entity handle = m_registry.create();
        m_registry.emplace<IdComponent>(handle, src.id);
        m_registry.emplace<NameComponent>(handle, src.name);
        m_registry.emplace<TransformComponent>(handle, src.transform);
        m_registry.emplace<HierarchyComponent>(handle, src.parent);
        m_registry.emplace<WorldTransformComponent>(handle, shared::Mat3(1.0f));
        m_idToEntity.emplace(src.id, handle);
    }

    // pass 2: drop missing parent links and guard against cycles
    const std::size_t maxDepth = m_idToEntity.size();
    auto view = m_registry.view<IdComponent, HierarchyComponent>();
    for (const entt::entity entity : view) {
        auto &idComp = view.get<IdComponent>(entity);
        auto &hierarchy = view.get<HierarchyComponent>(entity);
        if (hierarchy.parent == shared::kInvalidEntityId) {
            continue;
        }
        if (hierarchy.parent == idComp.id || !m_idToEntity.contains(hierarchy.parent)) {
            hierarchy.parent = shared::kInvalidEntityId;
            continue;
        }

        shared::EntityId current = hierarchy.parent;
        std::size_t remaining = maxDepth;
        while (current != shared::kInvalidEntityId && remaining > 0) {
            if (current == idComp.id) {
                hierarchy.parent = shared::kInvalidEntityId;
                break;
            }
            const auto it = m_idToEntity.find(current);
            if (it == m_idToEntity.end()) {
                break;
            }
            current = m_registry.get<HierarchyComponent>(it->second).parent;
            --remaining;
        }
    }

    updateWorldTransforms();
    return true;
}

bool RuntimeScene::loadFromFile(const std::string &path, std::string *outError)
{
    shared::Scene loaded;
    const auto result = shared::loadScene(path, loaded);
    if (!result.ok) {
        if (outError != nullptr) {
            *outError = result.error;
        }
        return false;
    }
    return instantiate(loaded);
}

void RuntimeScene::clear()
{
    m_name.clear();
    m_registry.clear();
    m_idToEntity.clear();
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

} // namespace kaira::runtime
