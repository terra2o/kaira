// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "undocommands.h"
#include "selectionutils.h"

#include <KLocalizedString>

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace
{
std::vector<kaira::shared::Entity> captureSubtree(const kaira::shared::Scene *scene, kaira::shared::EntityId rootId)
{
    std::vector<kaira::shared::Entity> result;
    if (scene == nullptr) {
        return result;
    }

    std::vector<kaira::shared::EntityId> ids{rootId};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto current = ids[i];
        const auto *entity = scene->findEntity(current);
        if (entity == nullptr) {
            continue;
        }
        result.push_back(*entity);
        for (const auto &candidate : scene->entities) {
            if (candidate.parent == current) {
                ids.push_back(candidate.id);
            }
        }
    }
    return result;
}
} // namespace

CreateEntityCommand::CreateEntityCommand(kaira::shared::Scene *scene,
                                         std::string name,
                                         kaira::shared::EntityId parentId,
                                         SceneSyncCallback onSync,
                                         std::vector<kaira::shared::ComponentData> initialComponents,
                                         QUndoCommand *parent)
    : QUndoCommand(i18n("Create Entity"), parent)
    , m_scene(scene)
    , m_onSync(std::move(onSync))
{
    m_entity.name = std::move(name);
    m_entity.parent = parentId;
    m_entity.components = std::move(initialComponents);
}

void CreateEntityCommand::undo()
{
    if (m_scene == nullptr || !m_initialized) {
        return;
    }
    m_scene->removeEntity(m_entity.id);
    if (m_onSync) {
        m_onSync(kaira::shared::kInvalidEntityId);
    }
}

void CreateEntityCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    if (!m_initialized) {
        auto &created = m_scene->createEntity(m_entity.name, m_entity.parent);
        created.components = m_entity.components;
        m_entity = created;
        m_initialized = true;
    } else if (m_scene->findEntity(m_entity.id) == nullptr) {
        m_scene->entities.push_back(m_entity);
        m_scene->syncNextId();
    }
    if (m_onSync) {
        m_onSync(m_entity.id);
    }
}

DeleteEntityCommand::DeleteEntityCommand(kaira::shared::Scene *scene, kaira::shared::EntityId entityId, SceneSyncCallback onSync, QUndoCommand *parent)
    : QUndoCommand(i18n("Delete Entity"), parent)
    , m_scene(scene)
    , m_rootId(entityId)
    , m_snapshot(captureSubtree(scene, entityId))
    , m_onSync(std::move(onSync))
{
}

void DeleteEntityCommand::undo()
{
    if (m_scene == nullptr || m_snapshot.empty()) {
        return;
    }
    for (const auto &entity : m_snapshot) {
        if (m_scene->findEntity(entity.id) == nullptr) {
            m_scene->entities.push_back(entity);
        }
    }
    m_scene->syncNextId();
    if (m_onSync) {
        m_onSync(m_rootId);
    }
}

void DeleteEntityCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    m_scene->removeEntity(m_rootId);
    if (m_onSync) {
        m_onSync(kaira::shared::kInvalidEntityId);
    }
}

RenameEntityCommand::RenameEntityCommand(kaira::shared::Scene *scene,
                                         kaira::shared::EntityId entityId,
                                         std::string oldName,
                                         std::string newName,
                                         SceneSyncCallback onSync,
                                         QUndoCommand *parent)
    : QUndoCommand(i18n("Rename Entity"), parent)
    , m_scene(scene)
    , m_entityId(entityId)
    , m_oldName(std::move(oldName))
    , m_newName(std::move(newName))
    , m_onSync(std::move(onSync))
{
}

void RenameEntityCommand::undo()
{
    if (m_scene == nullptr) {
        return;
    }
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->name = m_oldName;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

void RenameEntityCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->name = m_newName;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

ReparentEntityCommand::ReparentEntityCommand(kaira::shared::Scene *scene,
                                             kaira::shared::EntityId entityId,
                                             kaira::shared::EntityId oldParent,
                                             kaira::shared::EntityId newParent,
                                             kaira::shared::EntityId oldBeforeId,
                                             kaira::shared::EntityId newBeforeId,
                                             kaira::shared::Transform2D oldTransform,
                                             kaira::shared::Transform2D newTransform,
                                             SceneSyncCallback onSync,
                                             QUndoCommand *parent)
    : QUndoCommand(i18n("Move Entity"), parent)
    , m_scene(scene)
    , m_entityId(entityId)
    , m_oldParent(oldParent)
    , m_newParent(newParent)
    , m_oldBeforeId(oldBeforeId)
    , m_newBeforeId(newBeforeId)
    , m_oldTransform(oldTransform)
    , m_newTransform(newTransform)
    , m_onSync(std::move(onSync))
{
}

void ReparentEntityCommand::undo()
{
    if (m_scene == nullptr) {
        return;
    }
    m_scene->moveEntity(m_entityId, m_oldParent, m_oldBeforeId);
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->transform = m_oldTransform;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

void ReparentEntityCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    m_scene->moveEntity(m_entityId, m_newParent, m_newBeforeId);
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->transform = m_newTransform;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

RenameSceneCommand::RenameSceneCommand(kaira::shared::Scene *scene, std::string oldName, std::string newName, SceneSyncCallback onSync, QUndoCommand *parent)
    : QUndoCommand(i18n("Rename Scene"), parent)
    , m_scene(scene)
    , m_oldName(std::move(oldName))
    , m_newName(std::move(newName))
    , m_onSync(std::move(onSync))
{
}

void RenameSceneCommand::undo()
{
    if (m_scene == nullptr) {
        return;
    }
    m_scene->name = m_oldName;
    if (m_onSync) {
        m_onSync(kaira::shared::kInvalidEntityId);
    }
}

void RenameSceneCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    m_scene->name = m_newName;
    if (m_onSync) {
        m_onSync(kaira::shared::kInvalidEntityId);
    }
}

SetTransformCommand::SetTransformCommand(kaira::shared::Scene *scene,
                                         kaira::shared::EntityId entityId,
                                         kaira::shared::Transform2D oldTransform,
                                         kaira::shared::Transform2D newTransform,
                                         SceneSyncCallback onSync,
                                         QUndoCommand *parent)
    : QUndoCommand(i18n("Change Transform"), parent)
    , m_scene(scene)
    , m_entityId(entityId)
    , m_oldTransform(oldTransform)
    , m_newTransform(newTransform)
    , m_onSync(std::move(onSync))
{
}

int SetTransformCommand::id() const
{
    return kCommandId;
}

bool SetTransformCommand::mergeWith(const QUndoCommand *other)
{
    if (other->id() != id()) {
        return false;
    }
    const auto *otherCmd = static_cast<const SetTransformCommand *>(other);
    if (otherCmd->m_entityId != m_entityId) {
        return false;
    }
    m_newTransform = otherCmd->m_newTransform;
    return true;
}

void SetTransformCommand::undo()
{
    if (m_scene == nullptr) {
        return;
    }
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->transform = m_oldTransform;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

void SetTransformCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->transform = m_newTransform;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

SetScriptCommand::SetScriptCommand(kaira::shared::Scene *scene,
                                   kaira::shared::EntityId entityId,
                                   std::string oldScriptPath,
                                   std::string newScriptPath,
                                   SceneSyncCallback onSync,
                                   QUndoCommand *parent)
    : QUndoCommand(newScriptPath.empty() ? i18n("Detach Script") : i18n("Set Script"), parent)
    , m_scene(scene)
    , m_entityId(entityId)
    , m_oldScriptPath(std::move(oldScriptPath))
    , m_newScriptPath(std::move(newScriptPath))
    , m_onSync(std::move(onSync))
{
}

void SetScriptCommand::applyPath(const std::string &path)
{
    if (m_scene == nullptr) {
        return;
    }
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        if (path.empty()) {
            entity->removeComponent<kaira::shared::ScriptComponent>();
        } else {
            entity->setComponent(kaira::shared::ScriptComponent{path});
        }
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

void SetScriptCommand::undo()
{
    applyPath(m_oldScriptPath);
}

void SetScriptCommand::redo()
{
    applyPath(m_newScriptPath);
}

SetSignalConnectionsCommand::SetSignalConnectionsCommand(kaira::shared::Scene *scene,
                                                         kaira::shared::EntityId entityId,
                                                         std::vector<kaira::shared::SignalConnection> oldConnections,
                                                         std::vector<kaira::shared::SignalConnection> newConnections,
                                                         const QString &text,
                                                         SceneSyncCallback onSync,
                                                         QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_scene(scene)
    , m_entityId(entityId)
    , m_oldConnections(std::move(oldConnections))
    , m_newConnections(std::move(newConnections))
    , m_onSync(std::move(onSync))
{
}

void SetSignalConnectionsCommand::applyConnections(const std::vector<kaira::shared::SignalConnection> &connections)
{
    if (m_scene == nullptr) {
        return;
    }
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->signalConnections = connections;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

void SetSignalConnectionsCommand::undo()
{
    applyConnections(m_oldConnections);
}

void SetSignalConnectionsCommand::redo()
{
    applyConnections(m_newConnections);
}

SetSceneLightingCommand::SetSceneLightingCommand(kaira::shared::Scene *scene,
                                                 SceneLightingState oldState,
                                                 SceneLightingState newState,
                                                 const QString &text,
                                                 std::function<void()> onSync,
                                                 QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_scene(scene)
    , m_oldState(oldState)
    , m_newState(newState)
    , m_onSync(std::move(onSync))
{
}

void SetSceneLightingCommand::apply(const SceneLightingState &state)
{
    if (m_scene == nullptr) {
        return;
    }
    m_scene->lightingEnabled = state.enabled;
    m_scene->ambientColor = state.ambientColor;
    m_scene->ambientIntensity = state.ambientIntensity;
    m_scene->lightingQuality = state.quality;
    if (m_onSync) {
        m_onSync();
    }
}

void SetSceneLightingCommand::undo()
{
    apply(m_oldState);
}

void SetSceneLightingCommand::redo()
{
    apply(m_newState);
}

MakeInstanceLocalCommand::MakeInstanceLocalCommand(kaira::shared::Scene *scene,
                                                   kaira::shared::EntityId instanceRootId,
                                                   kaira::shared::SceneInstanceComponent oldInstance,
                                                   std::vector<kaira::shared::Entity> addedEntities,
                                                   SceneSyncCallback onSync,
                                                   QUndoCommand *parent)
    : QUndoCommand(i18n("Make Scene Instance Local"), parent)
    , m_scene(scene)
    , m_instanceRootId(instanceRootId)
    , m_oldInstance(std::move(oldInstance))
    , m_addedEntities(std::move(addedEntities))
    , m_onSync(std::move(onSync))
{
}

void MakeInstanceLocalCommand::undo()
{
    if (m_scene == nullptr) {
        return;
    }
    std::erase_if(m_scene->entities, [this](const kaira::shared::Entity &entity) {
        return std::any_of(m_addedEntities.begin(), m_addedEntities.end(), [&entity](const kaira::shared::Entity &added) {
            return entity.id == added.id;
        });
    });
    if (auto *instanceRoot = m_scene->findEntity(m_instanceRootId)) {
        instanceRoot->setComponent(m_oldInstance);
    }
    m_scene->syncNextId();
    if (m_onSync) {
        m_onSync(m_instanceRootId);
    }
}

void MakeInstanceLocalCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    for (const auto &entity : m_addedEntities) {
        if (m_scene->findEntity(entity.id) == nullptr) {
            m_scene->entities.push_back(entity);
        }
    }
    if (auto *instanceRoot = m_scene->findEntity(m_instanceRootId)) {
        instanceRoot->removeComponent<kaira::shared::SceneInstanceComponent>();
    }
    m_scene->syncNextId();
    if (m_onSync) {
        m_onSync(m_instanceRootId);
    }
}

ReplaceBranchWithInstanceCommand::ReplaceBranchWithInstanceCommand(kaira::shared::Scene *scene,
                                                                   kaira::shared::EntityId rootId,
                                                                   std::vector<kaira::shared::Entity> oldSubtree,
                                                                   kaira::shared::Entity newInstanceRoot,
                                                                   std::size_t rootIndex,
                                                                   SceneSyncCallback onSync,
                                                                   QUndoCommand *parent)
    : QUndoCommand(i18n("Save Branch as Scene"), parent)
    , m_scene(scene)
    , m_rootId(rootId)
    , m_oldSubtree(std::move(oldSubtree))
    , m_newInstanceRoot(std::move(newInstanceRoot))
    , m_rootIndex(rootIndex)
    , m_onSync(std::move(onSync))
{
}

void ReplaceBranchWithInstanceCommand::undo()
{
    if (m_scene == nullptr || m_oldSubtree.empty()) {
        return;
    }
    m_scene->removeEntity(m_rootId);

    const std::size_t insertPos = std::min(m_rootIndex, m_scene->entities.size());
    m_scene->entities.insert(m_scene->entities.begin() + static_cast<std::ptrdiff_t>(insertPos), m_oldSubtree[0]);
    for (std::size_t i = 1; i < m_oldSubtree.size(); ++i) {
        if (m_scene->findEntity(m_oldSubtree[i].id) == nullptr) {
            m_scene->entities.push_back(m_oldSubtree[i]);
        }
    }
    m_scene->syncNextId();
    if (m_onSync) {
        m_onSync(m_rootId);
    }
}

void ReplaceBranchWithInstanceCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    m_scene->removeEntity(m_rootId);
    const std::size_t insertPos = std::min(m_rootIndex, m_scene->entities.size());
    m_scene->entities.insert(m_scene->entities.begin() + static_cast<std::ptrdiff_t>(insertPos), m_newInstanceRoot);
    m_scene->syncNextId();
    if (m_onSync) {
        m_onSync(m_rootId);
    }
}

SetEntityFlagsCommand::SetEntityFlagsCommand(kaira::shared::Scene *scene,
                                             kaira::shared::EntityId entityId,
                                             bool oldVisible,
                                             bool oldEnabled,
                                             bool newVisible,
                                             bool newEnabled,
                                             SceneSyncCallback onSync,
                                             QUndoCommand *parent)
    : QUndoCommand(i18n("Edit Entity Flags"), parent)
    , m_scene(scene)
    , m_entityId(entityId)
    , m_oldVisible(oldVisible)
    , m_oldEnabled(oldEnabled)
    , m_newVisible(newVisible)
    , m_newEnabled(newEnabled)
    , m_onSync(std::move(onSync))
{
}

void SetEntityFlagsCommand::undo()
{
    apply(m_oldVisible, m_oldEnabled);
}

void SetEntityFlagsCommand::redo()
{
    apply(m_newVisible, m_newEnabled);
}

void SetEntityFlagsCommand::apply(bool visible, bool enabled)
{
    if (m_scene == nullptr) {
        return;
    }
    if (auto *entity = m_scene->findEntity(m_entityId)) {
        entity->visible = visible;
        entity->enabled = enabled;
    }
    if (m_onSync) {
        m_onSync(m_entityId);
    }
}

DeleteEntitiesCommand::DeleteEntitiesCommand(kaira::shared::Scene *scene,
                                             const std::vector<kaira::shared::EntityId> &entityIds,
                                             MultiSceneSyncCallback onSync,
                                             QUndoCommand *parent)
    : QUndoCommand(i18np("Delete Entity", "Delete %1 Entities", static_cast<int>(entityIds.size())), parent)
    , m_scene(scene)
    , m_onSync(std::move(onSync))
{
    if (m_scene == nullptr) {
        return;
    }
    m_rootIds = SelectionUtils::filterTopLevelEntities(*m_scene, entityIds);
    setText(i18np("Delete Entity", "Delete %1 Entities", static_cast<int>(m_rootIds.size())));

    std::unordered_set<kaira::shared::EntityId> seen;
    for (const auto rootId : m_rootIds) {
        const auto subtree = captureSubtree(m_scene, rootId);
        for (const auto &entity : subtree) {
            if (seen.insert(entity.id).second) {
                m_snapshot.push_back(entity);
            }
        }
    }
}

void DeleteEntitiesCommand::undo()
{
    if (m_scene == nullptr || m_snapshot.empty()) {
        return;
    }
    for (const auto &entity : m_snapshot) {
        if (m_scene->findEntity(entity.id) == nullptr) {
            m_scene->entities.push_back(entity);
        }
    }
    m_scene->syncNextId();
    if (m_onSync) {
        m_onSync(m_rootIds);
    }
}

void DeleteEntitiesCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    for (const auto rootId : m_rootIds) {
        m_scene->removeEntity(rootId);
    }
    if (m_onSync) {
        m_onSync({});
    }
}

ReparentEntitiesCommand::ReparentEntitiesCommand(kaira::shared::Scene *scene,
                                                 std::vector<ReparentEntry> entries,
                                                 MultiSceneSyncCallback onSync,
                                                 QUndoCommand *parent)
    : QUndoCommand(i18np("Move Entity", "Move %1 Entities", static_cast<int>(entries.size())), parent)
    , m_scene(scene)
    , m_entries(std::move(entries))
    , m_onSync(std::move(onSync))
{
}

std::vector<kaira::shared::EntityId> ReparentEntitiesCommand::affectedIds() const
{
    std::vector<kaira::shared::EntityId> ids;
    ids.reserve(m_entries.size());
    for (const auto &entry : m_entries) {
        ids.push_back(entry.entityId);
    }
    return ids;
}

void ReparentEntitiesCommand::undo()
{
    if (m_scene == nullptr) {
        return;
    }
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it) {
        m_scene->moveEntity(it->entityId, it->oldParent, it->oldBeforeId);
        if (auto *entity = m_scene->findEntity(it->entityId)) {
            entity->transform = it->oldTransform;
        }
    }
    if (m_onSync) {
        m_onSync(affectedIds());
    }
}

void ReparentEntitiesCommand::redo()
{
    if (m_scene == nullptr) {
        return;
    }
    for (const auto &entry : m_entries) {
        m_scene->moveEntity(entry.entityId, entry.newParent, entry.newBeforeId);
        if (auto *entity = m_scene->findEntity(entry.entityId)) {
            entity->transform = entry.newTransform;
        }
    }
    if (m_onSync) {
        m_onSync(affectedIds());
    }
}

SetTransformsCommand::SetTransformsCommand(kaira::shared::Scene *scene,
                                           std::vector<EntityTransformEntry> entries,
                                           const QString &text,
                                           MultiSceneSyncCallback onSync,
                                           bool allowMerge,
                                           QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_scene(scene)
    , m_entries(std::move(entries))
    , m_onSync(std::move(onSync))
    , m_allowMerge(allowMerge)
{
}

int SetTransformsCommand::id() const
{
    return m_allowMerge ? kCommandId : -1;
}

bool SetTransformsCommand::mergeWith(const QUndoCommand *other)
{
    if (!m_allowMerge || other->id() != id()) {
        return false;
    }
    const auto *otherCmd = static_cast<const SetTransformsCommand *>(other);
    if (otherCmd->text() != text() || otherCmd->m_entries.size() != m_entries.size()) {
        return false;
    }
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].entityId != otherCmd->m_entries[i].entityId) {
            return false;
        }
    }
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        m_entries[i].newTransform = otherCmd->m_entries[i].newTransform;
    }
    return true;
}

void SetTransformsCommand::undo()
{
    apply(false);
}

void SetTransformsCommand::redo()
{
    apply(true);
}

void SetTransformsCommand::apply(bool useNew)
{
    if (m_scene == nullptr) {
        return;
    }
    std::vector<kaira::shared::EntityId> ids;
    ids.reserve(m_entries.size());
    for (const auto &entry : m_entries) {
        ids.push_back(entry.entityId);
        if (auto *entity = m_scene->findEntity(entry.entityId)) {
            entity->transform = useNew ? entry.newTransform : entry.oldTransform;
        }
    }
    if (m_onSync) {
        m_onSync(ids);
    }
}

SetEntityFlagsBatchCommand::SetEntityFlagsBatchCommand(kaira::shared::Scene *scene,
                                                       std::vector<EntityFlagsEntry> entries,
                                                       const QString &text,
                                                       MultiSceneSyncCallback onSync,
                                                       QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_scene(scene)
    , m_entries(std::move(entries))
    , m_onSync(std::move(onSync))
{
}

void SetEntityFlagsBatchCommand::undo()
{
    apply(false);
}

void SetEntityFlagsBatchCommand::redo()
{
    apply(true);
}

void SetEntityFlagsBatchCommand::apply(bool useNew)
{
    if (m_scene == nullptr) {
        return;
    }
    std::vector<kaira::shared::EntityId> ids;
    ids.reserve(m_entries.size());
    for (const auto &entry : m_entries) {
        ids.push_back(entry.entityId);
        if (auto *entity = m_scene->findEntity(entry.entityId)) {
            entity->visible = useNew ? entry.newVisible : entry.oldVisible;
            entity->enabled = useNew ? entry.newEnabled : entry.oldEnabled;
        }
    }
    if (m_onSync) {
        m_onSync(ids);
    }
}

SetScriptBatchCommand::SetScriptBatchCommand(kaira::shared::Scene *scene,
                                             std::vector<ScriptPathEntry> entries,
                                             const QString &text,
                                             MultiSceneSyncCallback onSync,
                                             QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_scene(scene)
    , m_entries(std::move(entries))
    , m_onSync(std::move(onSync))
{
}

void SetScriptBatchCommand::undo()
{
    apply(false);
}

void SetScriptBatchCommand::redo()
{
    apply(true);
}

void SetScriptBatchCommand::apply(bool useNew)
{
    if (m_scene == nullptr) {
        return;
    }
    std::vector<kaira::shared::EntityId> ids;
    ids.reserve(m_entries.size());
    for (const auto &entry : m_entries) {
        ids.push_back(entry.entityId);
        auto *entity = m_scene->findEntity(entry.entityId);
        if (entity == nullptr) {
            continue;
        }
        const std::string &path = useNew ? entry.newPath : entry.oldPath;
        if (path.empty()) {
            entity->removeComponent<kaira::shared::ScriptComponent>();
        } else {
            entity->setComponent(kaira::shared::ScriptComponent{path});
        }
    }
    if (m_onSync) {
        m_onSync(ids);
    }
}
