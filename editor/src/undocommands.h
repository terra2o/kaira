// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <QUndoCommand>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using SceneSyncCallback = std::function<void(kaira::shared::EntityId)>;
using MultiSceneSyncCallback = std::function<void(const std::vector<kaira::shared::EntityId> &)>;

struct EntityTransformEntry {
    kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
    kaira::shared::Transform2D oldTransform{};
    kaira::shared::Transform2D newTransform{};
};

struct EntityFlagsEntry {
    kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
    bool oldVisible = true;
    bool oldEnabled = true;
    bool newVisible = true;
    bool newEnabled = true;
};

struct ScriptPathEntry {
    kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
    std::string oldPath;
    std::string newPath;
};

struct ReparentEntry {
    kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId oldParent = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId newParent = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId oldBeforeId = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId newBeforeId = kaira::shared::kInvalidEntityId;
    kaira::shared::Transform2D oldTransform{};
    kaira::shared::Transform2D newTransform{};
};

template<typename T>
struct ComponentEntry {
    kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
    std::optional<T> oldValue;
    std::optional<T> newValue;
};

class CreateEntityCommand : public QUndoCommand
{
public:
    CreateEntityCommand(kaira::shared::Scene *scene,
                        std::string name,
                        kaira::shared::EntityId parentId,
                        SceneSyncCallback onSync,
                        std::vector<kaira::shared::ComponentData> initialComponents = {},
                        QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::Entity m_entity;
    bool m_initialized = false;
    SceneSyncCallback m_onSync;
};

class DeleteEntityCommand : public QUndoCommand
{
public:
    DeleteEntityCommand(kaira::shared::Scene *scene, kaira::shared::EntityId entityId, SceneSyncCallback onSync, QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_rootId = kaira::shared::kInvalidEntityId;
    std::vector<kaira::shared::Entity> m_snapshot;
    SceneSyncCallback m_onSync;
};

class RenameEntityCommand : public QUndoCommand
{
public:
    RenameEntityCommand(kaira::shared::Scene *scene,
                        kaira::shared::EntityId entityId,
                        std::string oldName,
                        std::string newName,
                        SceneSyncCallback onSync,
                        QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    std::string m_oldName;
    std::string m_newName;
    SceneSyncCallback m_onSync;
};

class SetEntityFlagsCommand : public QUndoCommand
{
public:
    SetEntityFlagsCommand(kaira::shared::Scene *scene,
                          kaira::shared::EntityId entityId,
                          bool oldVisible,
                          bool oldEnabled,
                          bool newVisible,
                          bool newEnabled,
                          SceneSyncCallback onSync,
                          QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void apply(bool visible, bool enabled);

    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    bool m_oldVisible = true;
    bool m_oldEnabled = true;
    bool m_newVisible = true;
    bool m_newEnabled = true;
    SceneSyncCallback m_onSync;
};

class ReparentEntityCommand : public QUndoCommand
{
public:
    ReparentEntityCommand(kaira::shared::Scene *scene,
                          kaira::shared::EntityId entityId,
                          kaira::shared::EntityId oldParent,
                          kaira::shared::EntityId newParent,
                          kaira::shared::EntityId oldBeforeId,
                          kaira::shared::EntityId newBeforeId,
                          kaira::shared::Transform2D oldTransform,
                          kaira::shared::Transform2D newTransform,
                          SceneSyncCallback onSync,
                          QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId m_oldParent = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId m_newParent = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId m_oldBeforeId = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId m_newBeforeId = kaira::shared::kInvalidEntityId;
    kaira::shared::Transform2D m_oldTransform;
    kaira::shared::Transform2D m_newTransform;
    SceneSyncCallback m_onSync;
};

class RenameSceneCommand : public QUndoCommand
{
public:
    RenameSceneCommand(kaira::shared::Scene *scene, std::string oldName, std::string newName, SceneSyncCallback onSync, QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    std::string m_oldName;
    std::string m_newName;
    SceneSyncCallback m_onSync;
};

class SetTransformCommand : public QUndoCommand
{
public:
    static constexpr int kCommandId = 1;

    SetTransformCommand(kaira::shared::Scene *scene,
                        kaira::shared::EntityId entityId,
                        kaira::shared::Transform2D oldTransform,
                        kaira::shared::Transform2D newTransform,
                        SceneSyncCallback onSync,
                        QUndoCommand *parent = nullptr);

    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;
    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    kaira::shared::Transform2D m_oldTransform;
    kaira::shared::Transform2D m_newTransform;
    SceneSyncCallback m_onSync;
};

class SetScriptCommand : public QUndoCommand
{
public:
    SetScriptCommand(kaira::shared::Scene *scene,
                     kaira::shared::EntityId entityId,
                     std::string oldScriptPath,
                     std::string newScriptPath,
                     SceneSyncCallback onSync,
                     QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void applyPath(const std::string &path);

    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    std::string m_oldScriptPath;
    std::string m_newScriptPath;
    SceneSyncCallback m_onSync;
};

class SetSignalConnectionsCommand : public QUndoCommand
{
public:
    SetSignalConnectionsCommand(kaira::shared::Scene *scene,
                                kaira::shared::EntityId entityId,
                                std::vector<kaira::shared::SignalConnection> oldConnections,
                                std::vector<kaira::shared::SignalConnection> newConnections,
                                const QString &text,
                                SceneSyncCallback onSync,
                                QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void applyConnections(const std::vector<kaira::shared::SignalConnection> &connections);

    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    std::vector<kaira::shared::SignalConnection> m_oldConnections;
    std::vector<kaira::shared::SignalConnection> m_newConnections;
    SceneSyncCallback m_onSync;
};

template<typename T>
class SetComponentCommand : public QUndoCommand
{
public:
    SetComponentCommand(kaira::shared::Scene *scene,
                        kaira::shared::EntityId entityId,
                        std::optional<T> oldValue,
                        std::optional<T> newValue,
                        const QString &text,
                        SceneSyncCallback onSync,
                        QUndoCommand *parent = nullptr)
        : QUndoCommand(text, parent)
        , m_scene(scene)
        , m_entityId(entityId)
        , m_oldValue(std::move(oldValue))
        , m_newValue(std::move(newValue))
        , m_onSync(std::move(onSync))
    {
    }

    void undo() override
    {
        apply(m_oldValue);
    }

    void redo() override
    {
        apply(m_newValue);
    }

private:
    void apply(const std::optional<T> &value)
    {
        if (m_scene == nullptr) {
            return;
        }
        if (auto *entity = m_scene->findEntity(m_entityId)) {
            if (value.has_value()) {
                entity->setComponent(*value);
            } else {
                entity->removeComponent<T>();
            }
        }
        if (m_onSync) {
            m_onSync(m_entityId);
        }
    }

    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    std::optional<T> m_oldValue;
    std::optional<T> m_newValue;
    SceneSyncCallback m_onSync;
};

struct SceneLightingState {
    bool enabled = false;
    kaira::shared::Vec4 ambientColor{0.15f, 0.15f, 0.2f, 1.0f};
    float ambientIntensity = 1.0f;
    kaira::shared::LightingQuality quality = kaira::shared::LightingQuality::Quality;
};

class SetSceneLightingCommand : public QUndoCommand
{
public:
    SetSceneLightingCommand(kaira::shared::Scene *scene,
                            SceneLightingState oldState,
                            SceneLightingState newState,
                            const QString &text,
                            std::function<void()> onSync,
                            QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void apply(const SceneLightingState &state);

    kaira::shared::Scene *m_scene = nullptr;
    SceneLightingState m_oldState;
    SceneLightingState m_newState;
    std::function<void()> m_onSync;
};

class MakeInstanceLocalCommand : public QUndoCommand
{
public:
    MakeInstanceLocalCommand(kaira::shared::Scene *scene,
                             kaira::shared::EntityId instanceRootId,
                             kaira::shared::SceneInstanceComponent oldInstance,
                             std::vector<kaira::shared::Entity> addedEntities,
                             SceneSyncCallback onSync,
                             QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_instanceRootId = kaira::shared::kInvalidEntityId;
    kaira::shared::SceneInstanceComponent m_oldInstance;
    std::vector<kaira::shared::Entity> m_addedEntities;
    SceneSyncCallback m_onSync;
};

class ReplaceBranchWithInstanceCommand : public QUndoCommand
{
public:
    ReplaceBranchWithInstanceCommand(kaira::shared::Scene *scene,
                                     kaira::shared::EntityId rootId,
                                     std::vector<kaira::shared::Entity> oldSubtree,
                                     kaira::shared::Entity newInstanceRoot,
                                     std::size_t rootIndex,
                                     SceneSyncCallback onSync,
                                     QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_rootId = kaira::shared::kInvalidEntityId;
    std::vector<kaira::shared::Entity> m_oldSubtree;
    kaira::shared::Entity m_newInstanceRoot;
    std::size_t m_rootIndex = 0;
    SceneSyncCallback m_onSync;
};

class DeleteEntitiesCommand : public QUndoCommand
{
public:
    DeleteEntitiesCommand(kaira::shared::Scene *scene,
                          const std::vector<kaira::shared::EntityId> &entityIds,
                          MultiSceneSyncCallback onSync,
                          QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    std::vector<kaira::shared::EntityId> m_rootIds;
    std::vector<kaira::shared::Entity> m_snapshot;
    MultiSceneSyncCallback m_onSync;
};

class ReparentEntitiesCommand : public QUndoCommand
{
public:
    ReparentEntitiesCommand(kaira::shared::Scene *scene, std::vector<ReparentEntry> entries, MultiSceneSyncCallback onSync, QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    std::vector<kaira::shared::EntityId> affectedIds() const;

    kaira::shared::Scene *m_scene = nullptr;
    std::vector<ReparentEntry> m_entries;
    MultiSceneSyncCallback m_onSync;
};

class SetTransformsCommand : public QUndoCommand
{
public:
    static constexpr int kCommandId = 2;

    SetTransformsCommand(kaira::shared::Scene *scene,
                         std::vector<EntityTransformEntry> entries,
                         const QString &text,
                         MultiSceneSyncCallback onSync,
                         bool allowMerge = true,
                         QUndoCommand *parent = nullptr);

    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;
    void undo() override;
    void redo() override;

private:
    void apply(bool useNew);

    kaira::shared::Scene *m_scene = nullptr;
    std::vector<EntityTransformEntry> m_entries;
    MultiSceneSyncCallback m_onSync;
    bool m_allowMerge = true;
};

class SetEntityFlagsBatchCommand : public QUndoCommand
{
public:
    SetEntityFlagsBatchCommand(kaira::shared::Scene *scene,
                               std::vector<EntityFlagsEntry> entries,
                               const QString &text,
                               MultiSceneSyncCallback onSync,
                               QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void apply(bool useNew);

    kaira::shared::Scene *m_scene = nullptr;
    std::vector<EntityFlagsEntry> m_entries;
    MultiSceneSyncCallback m_onSync;
};

class SetScriptBatchCommand : public QUndoCommand
{
public:
    SetScriptBatchCommand(kaira::shared::Scene *scene,
                          std::vector<ScriptPathEntry> entries,
                          const QString &text,
                          MultiSceneSyncCallback onSync,
                          QUndoCommand *parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void apply(bool useNew);

    kaira::shared::Scene *m_scene = nullptr;
    std::vector<ScriptPathEntry> m_entries;
    MultiSceneSyncCallback m_onSync;
};

template<typename T>
class SetComponentBatchCommand : public QUndoCommand
{
public:
    SetComponentBatchCommand(kaira::shared::Scene *scene,
                             std::vector<ComponentEntry<T>> entries,
                             const QString &text,
                             MultiSceneSyncCallback onSync,
                             QUndoCommand *parent = nullptr)
        : QUndoCommand(text, parent)
        , m_scene(scene)
        , m_entries(std::move(entries))
        , m_onSync(std::move(onSync))
    {
    }

    void undo() override
    {
        apply(false);
    }

    void redo() override
    {
        apply(true);
    }

private:
    void apply(bool useNew)
    {
        if (m_scene == nullptr) {
            return;
        }
        std::vector<kaira::shared::EntityId> ids;
        ids.reserve(m_entries.size());
        for (const auto &entry : m_entries) {
            ids.push_back(entry.entityId);
            kaira::shared::Entity *entity = m_scene->findEntity(entry.entityId);
            if (entity == nullptr) {
                continue;
            }
            const auto &value = useNew ? entry.newValue : entry.oldValue;
            if (value.has_value()) {
                entity->setComponent(*value);
            } else {
                entity->template removeComponent<T>();
            }
        }
        if (m_onSync) {
            m_onSync(ids);
        }
    }

    kaira::shared::Scene *m_scene = nullptr;
    std::vector<ComponentEntry<T>> m_entries;
    MultiSceneSyncCallback m_onSync;
};
