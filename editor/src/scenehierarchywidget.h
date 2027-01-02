// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <QWidget>

#include <vector>

class QMenu;
class QTreeWidget;
class QTreeWidgetItem;
class QToolButton;
class QUndoStack;

class SceneHierarchyWidget : public QWidget
{
    Q_OBJECT

public:
    explicit SceneHierarchyWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent = nullptr);

    void rebuild();
    void setUndoStack(QUndoStack *undoStack);
    void setProjectRoot(const QString &path);
    void refreshEntityName(kaira::shared::EntityId id);
    void refreshSceneName();
    void selectEntity(kaira::shared::EntityId id);
    void selectEntities(const std::vector<kaira::shared::EntityId> &ids);
    void addChildCollider(kaira::shared::EntityId parentId);
    [[nodiscard]] kaira::shared::EntityId selectedEntityId() const;
    [[nodiscard]] std::vector<kaira::shared::EntityId> selectedEntityIds() const;

Q_SIGNALS:
    void entitySelected(kaira::shared::EntityId id);
    void entitiesSelected(const std::vector<kaira::shared::EntityId> &ids);
    void sceneSelected();
    void entityChanged(kaira::shared::EntityId id);
    void entitiesChanged(const std::vector<kaira::shared::EntityId> &ids);
    void sceneModified();

private Q_SLOTS:
    void onSelectionChanged();
    void onItemChanged(QTreeWidgetItem *item, int column);
    void onCustomContextMenu(const QPoint &pos);
    void onCreateEntity();
    void onCreateChildEntity();
    void onRenameEntity();
    void onDeleteEntity();

private:
    void populateCreateMenu(QMenu *menu, kaira::shared::EntityId parentId);
    void createEntityWithParent(kaira::shared::EntityId parentId, const std::string &name, std::vector<kaira::shared::ComponentData> initialComponents = {});
    void reparentEntities(const std::vector<kaira::shared::EntityId> &entityIds,
                          kaira::shared::EntityId newParentId,
                          kaira::shared::EntityId beforeId = kaira::shared::kInvalidEntityId,
                          bool keepWorldTransform = true);
    void attachScriptToEntities(const std::vector<kaira::shared::EntityId> &entityIds);
    void detachScriptFromEntities(const std::vector<kaira::shared::EntityId> &entityIds);
    void makeInstanceLocal(kaira::shared::EntityId instanceRootId);
    void applyOverridesToSource(kaira::shared::EntityId instanceRootId);
    void saveBranchAsScene(kaira::shared::EntityId rootId);
    QTreeWidgetItem *findItemById(kaira::shared::EntityId id) const;

    kaira::shared::Scene *m_scene = nullptr;
    QUndoStack *m_undoStack = nullptr;
    QString m_projectRoot;
    QTreeWidget *m_tree = nullptr;
    QToolButton *m_addButton = nullptr;
    QToolButton *m_deleteButton = nullptr;
    QToolButton *m_keepWorldTransformButton = nullptr;
    bool m_updating = false;
};
