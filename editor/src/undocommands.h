// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <QUndoCommand>

#include <functional>
#include <string>
#include <vector>

using SceneSyncCallback = std::function<void(kaira::shared::EntityId)>;

class CreateEntityCommand : public QUndoCommand
{
public:
    CreateEntityCommand(kaira::shared::Scene *scene,
                        std::string name,
                        kaira::shared::EntityId parentId,
                        SceneSyncCallback onSync,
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
    DeleteEntityCommand(kaira::shared::Scene *scene,
                        kaira::shared::EntityId entityId,
                        SceneSyncCallback onSync,
                        QUndoCommand *parent = nullptr);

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

class ReparentEntityCommand : public QUndoCommand
{
public:
    ReparentEntityCommand(kaira::shared::Scene *scene,
                          kaira::shared::EntityId entityId,
                          kaira::shared::EntityId oldParent,
                          kaira::shared::EntityId newParent,
                          kaira::shared::EntityId oldBeforeId,
                          kaira::shared::EntityId newBeforeId,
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
    SceneSyncCallback m_onSync;
};

class RenameSceneCommand : public QUndoCommand
{
public:
    RenameSceneCommand(kaira::shared::Scene *scene,
                       std::string oldName,
                       std::string newName,
                       SceneSyncCallback onSync,
                       QUndoCommand *parent = nullptr);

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
                        kaira::shared::Transform oldTransform,
                        kaira::shared::Transform newTransform,
                        SceneSyncCallback onSync,
                        QUndoCommand *parent = nullptr);

    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;
    void undo() override;
    void redo() override;

private:
    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    kaira::shared::Transform m_oldTransform;
    kaira::shared::Transform m_newTransform;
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
