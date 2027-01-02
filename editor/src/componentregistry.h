// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "undocommands.h"

#include <kaira/shared/components.hpp>
#include <kaira/shared/scene.hpp>

#include <KLocalizedString>

#include <QString>
#include <QUndoStack>

#include <algorithm>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

enum class ComponentMenuGroup {
    General,
    Lighting,
    Physics,
    SceneAndScript,
};

struct ComponentRegistryEntry {
    ComponentMenuGroup group = ComponentMenuGroup::General;
    QString label;
    bool isPhysicsBody = false;
    std::function<bool(const kaira::shared::Entity &)> has;
    /// empty for components that require a custom add flow (such as Script opening a file picker)
    std::function<
        void(kaira::shared::Scene *, QUndoStack *, const std::vector<kaira::shared::EntityId> &, const MultiSceneSyncCallback &, const std::function<void()> &)>
        add;
};

namespace ComponentRegistry
{

[[nodiscard]] bool hasPhysicsBody(const kaira::shared::Entity &entity);

template<typename T>
inline ComponentRegistryEntry makeEntry(ComponentMenuGroup group, QString label, bool isPhysicsBody = false)
{
    ComponentRegistryEntry entry;
    entry.group = group;
    entry.label = std::move(label);
    entry.isPhysicsBody = isPhysicsBody;
    entry.has = [](const kaira::shared::Entity &entity) {
        return entity.hasComponent<T>();
    };
    entry.add = [label = entry.label, isPhysicsBody](kaira::shared::Scene *scene,
                                                     QUndoStack *undoStack,
                                                     const std::vector<kaira::shared::EntityId> &entityIds,
                                                     const MultiSceneSyncCallback &onSync,
                                                     const std::function<void()> &onSceneModified) {
        if (scene == nullptr || entityIds.empty()) {
            return;
        }
        std::vector<ComponentEntry<T>> entries;
        for (const auto id : entityIds) {
            const auto *entity = scene->findEntity(id);
            if (entity == nullptr || entity->hasComponent<T>()) {
                continue;
            }
            if (isPhysicsBody && hasPhysicsBody(*entity)) {
                continue;
            }
            entries.push_back({id, std::nullopt, T{}});
        }
        if (entries.empty()) {
            return;
        }
        const QString text = entries.size() == 1 ? i18n("Add %1", label) : i18n("Add %1 (%2 Entities)", label, static_cast<int>(entries.size()));
        if (undoStack != nullptr) {
            undoStack->push(new SetComponentBatchCommand<T>(scene, std::move(entries), text, onSync));
            return;
        }
        std::vector<kaira::shared::EntityId> changedIds;
        changedIds.reserve(entries.size());
        for (const auto &item : entries) {
            if (auto *entity = scene->findEntity(item.entityId)) {
                entity->setComponent(T{});
                changedIds.push_back(item.entityId);
            }
        }
        if (!changedIds.empty()) {
            if (onSync) {
                onSync(changedIds);
            }
            if (onSceneModified) {
                onSceneModified();
            }
        }
    };
    return entry;
}

inline std::vector<ComponentRegistryEntry> entries()
{
    ComponentRegistryEntry scriptEntry;
    scriptEntry.group = ComponentMenuGroup::SceneAndScript;
    scriptEntry.label = i18n("Script");
    scriptEntry.has = [](const kaira::shared::Entity &entity) {
        const auto *script = entity.getComponent<kaira::shared::ScriptComponent>();
        return script != nullptr && !script->scriptPath.empty();
    };

    return {
        makeEntry<kaira::shared::SpriteComponent>(ComponentMenuGroup::General, i18n("Sprite")),
        makeEntry<kaira::shared::AnimatedSprite2DComponent>(ComponentMenuGroup::General, i18n("Animated Sprite 2D")),
        makeEntry<kaira::shared::AnimationPlayerComponent>(ComponentMenuGroup::General, i18n("Animation Player")),
        makeEntry<kaira::shared::Camera2DComponent>(ComponentMenuGroup::General, i18n("Camera 2D")),
        makeEntry<kaira::shared::AudioSourceComponent>(ComponentMenuGroup::General, i18n("Audio Source")),
        makeEntry<kaira::shared::TilemapComponent>(ComponentMenuGroup::General, i18n("Tilemap")),
        makeEntry<kaira::shared::ParticleEmitter2DComponent>(ComponentMenuGroup::General, i18n("Particle Emitter 2D")),

        makeEntry<kaira::shared::PointLight2DComponent>(ComponentMenuGroup::Lighting, i18n("Point Light 2D")),
        makeEntry<kaira::shared::DirectionalLight2DComponent>(ComponentMenuGroup::Lighting, i18n("Directional Light 2D")),
        makeEntry<kaira::shared::LightOccluder2DComponent>(ComponentMenuGroup::Lighting, i18n("Light Occluder 2D")),

        makeEntry<kaira::shared::Collider2DComponent>(ComponentMenuGroup::Physics, i18n("Collider 2D")),
        makeEntry<kaira::shared::Area2DComponent>(ComponentMenuGroup::Physics, i18n("Area 2D"), true),
        makeEntry<kaira::shared::CharacterBody2DComponent>(ComponentMenuGroup::Physics, i18n("Character Body 2D"), true),
        makeEntry<kaira::shared::StaticBody2DComponent>(ComponentMenuGroup::Physics, i18n("Static Body 2D"), true),
        makeEntry<kaira::shared::AnimatableBody2DComponent>(ComponentMenuGroup::Physics, i18n("Animatable Body 2D"), true),
        makeEntry<kaira::shared::RigidBody2DComponent>(ComponentMenuGroup::Physics, i18n("Rigid Body 2D"), true),

        makeEntry<kaira::shared::SceneInstanceComponent>(ComponentMenuGroup::SceneAndScript, i18n("Scene Instance")),
        std::move(scriptEntry),
    };
}

inline bool hasPhysicsBody(const kaira::shared::Entity &entity)
{
    const auto all = entries();
    return std::any_of(all.begin(), all.end(), [&entity](const auto &entry) {
        return entry.isPhysicsBody && entry.has(entity);
    });
}

} // namespace ComponentRegistry
