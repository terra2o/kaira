// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "scenehierarchywidget.h"
#include "undocommands.h"

#include <KLocalizedString>

#include <QHash>
#include <QHBoxLayout>
#include <QIcon>
#include <QMenu>
#include <QToolButton>
#include <QTreeWidget>
#include <QUndoStack>
#include <QVBoxLayout>

namespace
{
constexpr int kEntityIdRole = Qt::UserRole;
}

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

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::DoubleClicked);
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
        rootItem->setFlags(rootItem->flags() | Qt::ItemIsEditable);
        rootItem->setData(0, kEntityIdRole, QVariant::fromValue<qulonglong>(kaira::shared::kInvalidEntityId));

        QHash<kaira::shared::EntityId, QTreeWidgetItem *> itemsById;
        itemsById.insert(kaira::shared::kInvalidEntityId, rootItem);

        // create all items first so parent ordering in the flat vector does not matter
        for (const auto &entity : m_scene->entities) {
            auto *item = new QTreeWidgetItem();
            item->setText(0, QString::fromStdString(entity.name));
            item->setIcon(0, QIcon::fromTheme(QStringLiteral("draw-cuboid")));
            item->setFlags(item->flags() | Qt::ItemIsEditable);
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
    const auto id = selectedEntityId();
    m_deleteButton->setEnabled(id != kaira::shared::kInvalidEntityId);
    Q_EMIT entitySelected(id);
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
                    rebuild();
                }));
            } else {
                m_scene->name = newName;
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
                Q_EMIT entitySelected(targetId);
            }));
        } else {
            entity->name = newName;
            Q_EMIT entitySelected(id);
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
