// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "scenehierarchywidget.h"
#include "undocommands.h"

#include <KLocalizedString>

#include <QDropEvent>
#include <QHash>
#include <QHBoxLayout>
#include <QIcon>
#include <QMenu>
#include <QToolButton>
#include <QTreeWidget>
#include <QUndoStack>
#include <QVBoxLayout>

#include <functional>

namespace
{
constexpr int kEntityIdRole = Qt::UserRole;

class SceneTreeWidget : public QTreeWidget
{
public:
    using MoveCallback =
        std::function<void(kaira::shared::EntityId, kaira::shared::EntityId, kaira::shared::EntityId)>;

    explicit SceneTreeWidget(MoveCallback onMove, QWidget *parent = nullptr)
        : QTreeWidget(parent)
        , m_onMove(std::move(onMove))
    {
    }

protected:
    void dropEvent(QDropEvent *event) override
    {
        QTreeWidgetItem *draggedItem = currentItem();
        if (draggedItem == nullptr) {
            event->ignore();
            return;
        }
        const auto draggedId =
            static_cast<kaira::shared::EntityId>(draggedItem->data(0, kEntityIdRole).toULongLong());
        if (draggedId == kaira::shared::kInvalidEntityId) {
            event->ignore();
            return;
        }

        QTreeWidgetItem *targetItem = itemAt(event->position().toPoint());
        kaira::shared::EntityId newParentId = kaira::shared::kInvalidEntityId;
        kaira::shared::EntityId beforeId = kaira::shared::kInvalidEntityId;

        if (targetItem != nullptr) {
            const auto pos = dropIndicatorPosition();
            if (pos == QAbstractItemView::OnItem) {
                newParentId =
                    static_cast<kaira::shared::EntityId>(targetItem->data(0, kEntityIdRole).toULongLong());
            } else if (QTreeWidgetItem *parentItem = targetItem->parent()) {
                newParentId =
                    static_cast<kaira::shared::EntityId>(parentItem->data(0, kEntityIdRole).toULongLong());
                if (pos == QAbstractItemView::AboveItem) {
                    beforeId =
                        static_cast<kaira::shared::EntityId>(targetItem->data(0, kEntityIdRole).toULongLong());
                } else if (pos == QAbstractItemView::BelowItem) {
                    const int nextIndex = parentItem->indexOfChild(targetItem) + 1;
                    if (nextIndex < parentItem->childCount()) {
                        beforeId = static_cast<kaira::shared::EntityId>(
                            parentItem->child(nextIndex)->data(0, kEntityIdRole).toULongLong());
                    }
                }
            }
        }

        // ignore Qt's internal move so the tree stays driven by shared::Scene
        event->ignore();
        if (m_onMove) {
            m_onMove(draggedId, newParentId, beforeId);
        }
    }

private:
    MoveCallback m_onMove;
};
} // namespace

SceneHierarchyWidget::SceneHierarchyWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent)
    : QWidget(parent)
    , m_scene(scene)
    , m_undoStack(undoStack)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    auto *toolbarLayout = new QHBoxLayout();
    toolbarLayout->setContentsMargins(2, 2, 2, 0);

    m_addButton = new QToolButton(this);
    m_addButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    m_addButton->setToolTip(i18n("Create Entity"));
    m_addButton->setAutoRaise(true);
    toolbarLayout->addWidget(m_addButton);

    m_deleteButton = new QToolButton(this);
    m_deleteButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    m_deleteButton->setToolTip(i18n("Delete Entity"));
    m_deleteButton->setAutoRaise(true);
    m_deleteButton->setEnabled(false);
    toolbarLayout->addWidget(m_deleteButton);

    toolbarLayout->addStretch();
    layout->addLayout(toolbarLayout);

    m_tree = new SceneTreeWidget(
        [this](kaira::shared::EntityId entityId,
               kaira::shared::EntityId newParentId,
               kaira::shared::EntityId beforeId) {
            reparentEntity(entityId, newParentId, beforeId);
        },
        this);
    m_tree->setHeaderHidden(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::DoubleClicked);
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    layout->addWidget(m_tree);

    connect(m_addButton, &QToolButton::clicked, this, &SceneHierarchyWidget::onCreateEntity);
    connect(m_deleteButton, &QToolButton::clicked, this, &SceneHierarchyWidget::onDeleteEntity);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &SceneHierarchyWidget::onSelectionChanged);
    connect(m_tree, &QTreeWidget::itemChanged, this, &SceneHierarchyWidget::onItemChanged);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &SceneHierarchyWidget::onCustomContextMenu);

    rebuild();
}

void SceneHierarchyWidget::rebuild()
{
    const kaira::shared::EntityId previousSelection = selectedEntityId();
    m_updating = true;
    m_tree->clear();

    if (m_scene != nullptr) {
        auto *rootItem = new QTreeWidgetItem(m_tree, {QString::fromStdString(m_scene->name)});
        rootItem->setIcon(0, QIcon::fromTheme(QStringLiteral("folder")));
        rootItem->setFlags((rootItem->flags() | Qt::ItemIsEditable | Qt::ItemIsDropEnabled) & ~Qt::ItemIsDragEnabled);
        rootItem->setData(0, kEntityIdRole, QVariant::fromValue<qulonglong>(kaira::shared::kInvalidEntityId));

        QHash<kaira::shared::EntityId, QTreeWidgetItem *> itemsById;
        itemsById.insert(kaira::shared::kInvalidEntityId, rootItem);

        // create all items first so parent ordering in the flat vector does not matter
        for (const auto &entity : m_scene->entities) {
            auto *item = new QTreeWidgetItem();
            item->setText(0, QString::fromStdString(entity.name));
            item->setIcon(0, QIcon::fromTheme(QStringLiteral("draw-cuboid")));
            item->setFlags(item->flags() | Qt::ItemIsEditable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
            item->setData(0, kEntityIdRole, QVariant::fromValue<qulonglong>(entity.id));
            itemsById.insert(entity.id, item);
        }

        for (const auto &entity : m_scene->entities) {
            QTreeWidgetItem *item = itemsById.value(entity.id);
            QTreeWidgetItem *parentItem = itemsById.value(entity.parent, rootItem);
            parentItem->addChild(item);
        }

        m_tree->expandAll();
    }

    m_updating = false;

    if (previousSelection != kaira::shared::kInvalidEntityId) {
        if (QTreeWidgetItem *item = findItemById(previousSelection)) {
            m_tree->setCurrentItem(item);
        }
    }
    m_deleteButton->setEnabled(selectedEntityId() != kaira::shared::kInvalidEntityId);
}

void SceneHierarchyWidget::refreshEntityName(kaira::shared::EntityId id)
{
    if (m_scene == nullptr) {
        return;
    }
    const auto *entity = m_scene->findEntity(id);
    if (entity == nullptr) {
        return;
    }
    QTreeWidgetItem *item = findItemById(id);
    if (item == nullptr) {
        return;
    }

    m_updating = true;
    item->setText(0, QString::fromStdString(entity->name));
    m_updating = false;
}

void SceneHierarchyWidget::refreshSceneName()
{
    if (m_scene == nullptr) {
        return;
    }
    if (QTreeWidgetItem *rootItem = findItemById(kaira::shared::kInvalidEntityId)) {
        m_updating = true;
        rootItem->setText(0, QString::fromStdString(m_scene->name));
        m_updating = false;
    }
}

void SceneHierarchyWidget::selectEntity(kaira::shared::EntityId id)
{
    m_updating = true;
    m_tree->clearSelection();
    if (id != kaira::shared::kInvalidEntityId) {
        if (QTreeWidgetItem *item = findItemById(id)) {
            item->setSelected(true);
            m_tree->setCurrentItem(item);
            m_tree->scrollToItem(item);
        }
    }
    m_updating = false;
    onSelectionChanged();
}

kaira::shared::EntityId SceneHierarchyWidget::selectedEntityId() const
{
    const auto items = m_tree->selectedItems();
    if (items.isEmpty()) {
        return kaira::shared::kInvalidEntityId;
    }
    return static_cast<kaira::shared::EntityId>(items.first()->data(0, kEntityIdRole).toULongLong());
}

void SceneHierarchyWidget::onSelectionChanged()
{
    if (m_updating) {
        return;
    }
    const auto items = m_tree->selectedItems();
    if (items.isEmpty()) {
        m_deleteButton->setEnabled(false);
        Q_EMIT entitySelected(kaira::shared::kInvalidEntityId);
        return;
    }
    const auto id = static_cast<kaira::shared::EntityId>(items.first()->data(0, kEntityIdRole).toULongLong());
    m_deleteButton->setEnabled(id != kaira::shared::kInvalidEntityId);
    if (id == kaira::shared::kInvalidEntityId) {
        Q_EMIT sceneSelected();
    } else {
        Q_EMIT entitySelected(id);
    }
}

void SceneHierarchyWidget::onItemChanged(QTreeWidgetItem *item, int column)
{
    if (m_updating || m_scene == nullptr || column != 0) {
        return;
    }
    const auto id = static_cast<kaira::shared::EntityId>(item->data(0, kEntityIdRole).toULongLong());
    const std::string newName = item->text(0).trimmed().toStdString();

    if (id == kaira::shared::kInvalidEntityId) {
        if (newName.empty()) {
            m_updating = true;
            item->setText(0, QString::fromStdString(m_scene->name));
            m_updating = false;
            return;
        }
        if (m_scene->name != newName) {
            const std::string oldName = m_scene->name;
            if (m_undoStack != nullptr) {
                m_undoStack->push(new RenameSceneCommand(m_scene, oldName, newName, [this](kaira::shared::EntityId) {
                    refreshSceneName();
                    Q_EMIT entityChanged(kaira::shared::kInvalidEntityId);
                }));
            } else {
                m_scene->name = newName;
                Q_EMIT entityChanged(kaira::shared::kInvalidEntityId);
                Q_EMIT sceneModified();
            }
        }
        return;
    }

    auto *entity = m_scene->findEntity(id);
    if (entity == nullptr) {
        return;
    }
    if (newName.empty()) {
        m_updating = true;
        item->setText(0, QString::fromStdString(entity->name));
        m_updating = false;
        return;
    }
    if (entity->name != newName) {
        const std::string oldName = entity->name;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new RenameEntityCommand(m_scene, id, oldName, newName, [this](kaira::shared::EntityId targetId) {
                refreshEntityName(targetId);
                Q_EMIT entityChanged(targetId);
            }));
        } else {
            entity->name = newName;
            Q_EMIT entityChanged(id);
            Q_EMIT sceneModified();
        }
    }
}

void SceneHierarchyWidget::onCustomContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    const auto id = item ? static_cast<kaira::shared::EntityId>(item->data(0, kEntityIdRole).toULongLong())
                         : kaira::shared::kInvalidEntityId;

    QMenu menu(this);
    QAction *createAction = menu.addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Create Entity"));
    connect(createAction, &QAction::triggered, this, &SceneHierarchyWidget::onCreateEntity);

    if (id != kaira::shared::kInvalidEntityId) {
        QAction *createChildAction =
            menu.addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Create Child Entity"));
        connect(createChildAction, &QAction::triggered, this, &SceneHierarchyWidget::onCreateChildEntity);

        menu.addSeparator();

        QAction *renameAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename"));
        connect(renameAction, &QAction::triggered, this, &SceneHierarchyWidget::onRenameEntity);

        QAction *deleteAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("Delete"));
        connect(deleteAction, &QAction::triggered, this, &SceneHierarchyWidget::onDeleteEntity);
    } else if (item != nullptr) {
        menu.addSeparator();
        QAction *renameAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename"));
        connect(renameAction, &QAction::triggered, this, [this, item]() {
            m_tree->editItem(item, 0);
        });
    }

    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void SceneHierarchyWidget::onCreateEntity()
{
    createEntityWithParent(kaira::shared::kInvalidEntityId);
}

void SceneHierarchyWidget::onCreateChildEntity()
{
    createEntityWithParent(selectedEntityId());
}

void SceneHierarchyWidget::createEntityWithParent(kaira::shared::EntityId parentId)
{
    if (m_scene == nullptr) {
        return;
    }
    const std::string name = i18n("Entity").toStdString();
    if (m_undoStack != nullptr) {
        m_undoStack->push(new CreateEntityCommand(m_scene, name, parentId, [this](kaira::shared::EntityId targetId) {
            rebuild();
            if (targetId != kaira::shared::kInvalidEntityId) {
                if (QTreeWidgetItem *item = findItemById(targetId)) {
                    m_tree->setCurrentItem(item);
                }
            }
            Q_EMIT entitySelected(targetId);
        }));
    } else {
        const auto &entity = m_scene->createEntity(name, parentId);
        const auto newId = entity.id;
        rebuild();
        if (QTreeWidgetItem *item = findItemById(newId)) {
            m_tree->setCurrentItem(item);
        }
        Q_EMIT entitySelected(newId);
        Q_EMIT sceneModified();
    }
}

void SceneHierarchyWidget::reparentEntity(kaira::shared::EntityId entityId,
                                            kaira::shared::EntityId newParentId,
                                            kaira::shared::EntityId beforeId)
{
    if (m_scene == nullptr || entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    const auto *entity = m_scene->findEntity(entityId);
    if (entity == nullptr || entityId == newParentId || entityId == beforeId) {
        return;
    }
    // reject cycles before pushing onto the undo stack
    if (newParentId != kaira::shared::kInvalidEntityId) {
        kaira::shared::EntityId currentId = newParentId;
        std::size_t remaining = m_scene->entities.size();
        while (currentId != kaira::shared::kInvalidEntityId && remaining > 0) {
            if (currentId == entityId) {
                return;
            }
            const auto *ancestor = m_scene->findEntity(currentId);
            if (ancestor == nullptr) {
                return;
            }
            currentId = ancestor->parent;
            --remaining;
        }
    }

    const auto oldParentId = entity->parent;
    kaira::shared::EntityId oldBeforeId = kaira::shared::kInvalidEntityId;
    if (QTreeWidgetItem *item = findItemById(entityId)) {
        if (QTreeWidgetItem *parentItem = item->parent()) {
            const int nextIndex = parentItem->indexOfChild(item) + 1;
            if (nextIndex < parentItem->childCount()) {
                oldBeforeId = static_cast<kaira::shared::EntityId>(
                    parentItem->child(nextIndex)->data(0, kEntityIdRole).toULongLong());
            }
        }
    }
    if (oldParentId == newParentId && oldBeforeId == beforeId) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new ReparentEntityCommand(
            m_scene,
            entityId,
            oldParentId,
            newParentId,
            oldBeforeId,
            beforeId,
            [this](kaira::shared::EntityId targetId) {
                rebuild();
                if (QTreeWidgetItem *item = findItemById(targetId)) {
                    m_tree->setCurrentItem(item);
                }
                Q_EMIT entitySelected(targetId);
            }));
    } else if (m_scene->moveEntity(entityId, newParentId, beforeId)) {
        rebuild();
        if (QTreeWidgetItem *item = findItemById(entityId)) {
            m_tree->setCurrentItem(item);
        }
        Q_EMIT entitySelected(entityId);
        Q_EMIT sceneModified();
    }
}

void SceneHierarchyWidget::onRenameEntity()
{
    const auto id = selectedEntityId();
    if (id == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (QTreeWidgetItem *item = findItemById(id)) {
        m_tree->editItem(item, 0);
    }
}

void SceneHierarchyWidget::onDeleteEntity()
{
    if (m_scene == nullptr) {
        return;
    }
    const auto id = selectedEntityId();
    if (id == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new DeleteEntityCommand(m_scene, id, [this](kaira::shared::EntityId targetId) {
            rebuild();
            if (targetId != kaira::shared::kInvalidEntityId) {
                if (QTreeWidgetItem *item = findItemById(targetId)) {
                    m_tree->setCurrentItem(item);
                }
            }
            Q_EMIT entitySelected(targetId);
        }));
    } else if (m_scene->removeEntity(id)) {
        rebuild();
        Q_EMIT entitySelected(kaira::shared::kInvalidEntityId);
        Q_EMIT sceneModified();
    }
}

QTreeWidgetItem *SceneHierarchyWidget::findItemById(kaira::shared::EntityId id) const
{
    QTreeWidgetItemIterator it(m_tree);
    while (*it != nullptr) {
        const auto itemId = static_cast<kaira::shared::EntityId>((*it)->data(0, kEntityIdRole).toULongLong());
        if (itemId == id) {
            return *it;
        }
        ++it;
    }
    return nullptr;
}
