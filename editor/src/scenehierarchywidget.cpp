// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "scenehierarchywidget.h"
#include "undocommands.h"

#include <kaira/shared/scene_resolver.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KLocalizedString>
#include <KMessageBox>

#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QIcon>
#include <QMenu>
#include <QMimeData>
#include <QToolButton>
#include <QTreeWidget>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace
{
constexpr int kEntityIdRole = Qt::UserRole;

kaira::shared::EntityId entityIdFromItem(const QTreeWidgetItem *item)
{
    if (item == nullptr) {
        return kaira::shared::kInvalidEntityId;
    }
    return static_cast<kaira::shared::EntityId>(item->data(0, kEntityIdRole).toULongLong());
}

bool hasSceneFileUrl(const QMimeData *mimeData)
{
    if (mimeData == nullptr || !mimeData->hasUrls()) {
        return false;
    }
    for (const QUrl &url : mimeData->urls()) {
        if (url.toLocalFile().endsWith(QStringLiteral(".kscene"), Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

class SceneTreeWidget : public QTreeWidget
{
public:
    using MoveCallback = std::function<void(kaira::shared::EntityId, kaira::shared::EntityId, kaira::shared::EntityId, bool invertKeepWorld)>;
    using SceneFileDropCallback = std::function<void(const QString &filePath, kaira::shared::EntityId parentId)>;

    explicit SceneTreeWidget(MoveCallback onMove, SceneFileDropCallback onSceneFileDropped, QWidget *parent = nullptr)
        : QTreeWidget(parent)
        , m_onMove(std::move(onMove))
        , m_onSceneFileDropped(std::move(onSceneFileDropped))
    {
    }

protected:
    QStringList mimeTypes() const override
    {
        QStringList types = QTreeWidget::mimeTypes();
        types.append(QStringLiteral("text/uri-list"));
        return types;
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (hasSceneFileUrl(event->mimeData())) {
            event->acceptProposedAction();
            return;
        }
        QTreeWidget::dragEnterEvent(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (hasSceneFileUrl(event->mimeData())) {
            event->acceptProposedAction();
            return;
        }
        QTreeWidget::dragMoveEvent(event);
    }

    void dropEvent(QDropEvent *event) override
    {
        if (event->mimeData()->hasUrls()) {
            QTreeWidgetItem *targetItem = itemAt(event->position().toPoint());
            const kaira::shared::EntityId parentId = (targetItem != nullptr) ? entityIdFromItem(targetItem) : kaira::shared::kInvalidEntityId;
            bool handled = false;
            for (const QUrl &url : event->mimeData()->urls()) {
                const QString localPath = url.toLocalFile();
                if (!localPath.endsWith(QStringLiteral(".kscene"), Qt::CaseInsensitive)) {
                    continue;
                }
                if (m_onSceneFileDropped) {
                    m_onSceneFileDropped(localPath, parentId);
                    handled = true;
                }
            }
            if (handled) {
                event->acceptProposedAction();
                return;
            }
        }

        QTreeWidgetItem *draggedItem = currentItem();
        if (draggedItem == nullptr) {
            event->ignore();
            return;
        }
        const auto draggedId = entityIdFromItem(draggedItem);
        if (draggedId == kaira::shared::kInvalidEntityId) {
            event->ignore();
            return;
        }

        QTreeWidgetItem *targetItem = itemAt(event->position().toPoint());
        kaira::shared::EntityId newParentId = kaira::shared::kInvalidEntityId;
        kaira::shared::EntityId beforeId = kaira::shared::kInvalidEntityId;

        const bool invertKeepWorld = (event->modifiers() & Qt::ShiftModifier) != 0;
        const auto finishDrop = [&]() {
            // ignore Qt's internal move so the tree stays driven by shared::Scene
            event->ignore();
            if (m_onMove) {
                m_onMove(draggedId, newParentId, beforeId, invertKeepWorld);
            }
        };

        if (targetItem == nullptr) {
            finishDrop();
            return;
        }

        const auto pos = dropIndicatorPosition();
        if (pos == QAbstractItemView::OnItem) {
            newParentId = entityIdFromItem(targetItem);
            finishDrop();
            return;
        }

        QTreeWidgetItem *parentItem = targetItem->parent();
        if (parentItem == nullptr) {
            finishDrop();
            return;
        }

        newParentId = entityIdFromItem(parentItem);
        if (pos == QAbstractItemView::AboveItem) {
            beforeId = entityIdFromItem(targetItem);
        } else if (pos == QAbstractItemView::BelowItem) {
            const int nextIndex = parentItem->indexOfChild(targetItem) + 1;
            if (nextIndex < parentItem->childCount()) {
                beforeId = entityIdFromItem(parentItem->child(nextIndex));
            }
        }
        finishDrop();
    }

private:
    MoveCallback m_onMove;
    SceneFileDropCallback m_onSceneFileDropped;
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
    m_addButton->setPopupMode(QToolButton::InstantPopup);
    auto *addMenu = new QMenu(m_addButton);
    populateCreateMenu(addMenu, kaira::shared::kInvalidEntityId);
    m_addButton->setMenu(addMenu);
    toolbarLayout->addWidget(m_addButton);

    m_deleteButton = new QToolButton(this);
    m_deleteButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    m_deleteButton->setToolTip(i18n("Delete Entity"));
    m_deleteButton->setAutoRaise(true);
    m_deleteButton->setEnabled(false);
    toolbarLayout->addWidget(m_deleteButton);

    m_keepWorldTransformButton = new QToolButton(this);
    m_keepWorldTransformButton->setIcon(QIcon::fromTheme(QStringLiteral("transform-move")));
    m_keepWorldTransformButton->setText(i18n("Keep World"));
    m_keepWorldTransformButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_keepWorldTransformButton->setToolTip(i18n("Keep world transform when reparenting (hold Shift on drop to invert)"));
    m_keepWorldTransformButton->setCheckable(true);
    m_keepWorldTransformButton->setChecked(true);
    m_keepWorldTransformButton->setAutoRaise(true);
    toolbarLayout->addWidget(m_keepWorldTransformButton);

    toolbarLayout->addStretch();
    layout->addLayout(toolbarLayout);

    m_tree = new SceneTreeWidget(
        [this](kaira::shared::EntityId entityId, kaira::shared::EntityId newParentId, kaira::shared::EntityId beforeId, bool invertKeepWorld) {
            const bool baseKeepWorld = m_keepWorldTransformButton->isChecked();
            const bool keepWorld = invertKeepWorld ? !baseKeepWorld : baseKeepWorld;
            reparentEntity(entityId, newParentId, beforeId, keepWorld);
        },
        [this](const QString &filePath, kaira::shared::EntityId parentId) {
            QString storedPath = filePath;
            if (!m_projectRoot.isEmpty()) {
                const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
                const QString canonicalFile = QFileInfo(filePath).canonicalFilePath();
                const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
                if (!relative.startsWith(QStringLiteral("..")) && !QFileInfo(relative).isAbsolute()) {
                    storedPath = relative;
                }
            }
            kaira::shared::SceneInstanceComponent instance;
            instance.scenePath = storedPath.toStdString();
            const std::string entityName = QFileInfo(filePath).completeBaseName().toStdString();
            createEntityWithParent(parentId, entityName, {std::move(instance)});
        },
        this);
    m_tree->setHeaderHidden(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::DoubleClicked);
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::DragDrop);
    layout->addWidget(m_tree);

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

        // resolve nested scene instances when a project root is known so their children appear read-only
        kaira::shared::ResolvedScene resolved;
        const kaira::shared::Scene *displayScene = m_scene;
        if (!m_projectRoot.isEmpty()) {
            const auto loader = [this](const std::string &scenePath, kaira::shared::Scene &outScene) {
                const QString fullPath = QFileInfo(QString::fromStdString(scenePath)).isAbsolute()
                    ? QString::fromStdString(scenePath)
                    : QDir(m_projectRoot).filePath(QString::fromStdString(scenePath));
                return kaira::shared::loadScene(fullPath.toStdString(), outScene);
            };
            const auto resolveRes = kaira::shared::resolveScene(*m_scene, loader);
            if (resolveRes.ok) {
                resolved = resolveRes.resolved;
                displayScene = &resolved.scene;
            }
        }

        const QColor mutedColor = m_tree->palette().color(QPalette::Disabled, QPalette::Text);

        // create all items first so parent ordering in the flat vector does not matter
        for (const auto &entity : displayScene->entities) {
            auto *item = new QTreeWidgetItem();
            item->setText(0, QString::fromStdString(entity.name));

            const auto provIt = resolved.provenance.find(entity.id);
            if (provIt != resolved.provenance.end()) {
                item->setIcon(0, QIcon::fromTheme(QStringLiteral("link")));
                item->setForeground(0, mutedColor);
                item->setToolTip(0, i18n("Instanced from %1", QString::fromStdString(provIt->second.sourceScenePath)));
                item->setFlags(item->flags() & ~(Qt::ItemIsEditable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled));
                item->setData(0, kEntityIdRole, QVariant::fromValue<qulonglong>(kaira::shared::kInvalidEntityId));
            } else {
                const bool isInstanceRoot = entity.hasComponent<kaira::shared::SceneInstanceComponent>();
                const bool isParticleEmitter = entity.hasComponent<kaira::shared::ParticleEmitter2DComponent>();
                const bool isPointLight = entity.hasComponent<kaira::shared::PointLight2DComponent>();
                const bool isDirLight = entity.hasComponent<kaira::shared::DirectionalLight2DComponent>();
                const bool isOccluder = entity.hasComponent<kaira::shared::LightOccluder2DComponent>();
                QString iconName = QStringLiteral("draw-cuboid");
                if (isInstanceRoot) {
                    iconName = QStringLiteral("insert-link");
                } else if (isParticleEmitter) {
                    iconName = QStringLiteral("preferences-desktop-effects");
                } else if (isPointLight) {
                    iconName = QStringLiteral("lightbulb");
                } else if (isDirLight) {
                    iconName = QStringLiteral("weather-clear");
                } else if (isOccluder) {
                    iconName = QStringLiteral("draw-rectangle");
                }
                item->setIcon(0, QIcon::fromTheme(iconName));
                item->setFlags(item->flags() | Qt::ItemIsEditable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
                item->setData(0, kEntityIdRole, QVariant::fromValue<qulonglong>(entity.id));
            }
            itemsById.insert(entity.id, item);
        }

        for (const auto &entity : displayScene->entities) {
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
    return entityIdFromItem(items.first());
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
    const auto id = entityIdFromItem(items.first());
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
    const auto id = entityIdFromItem(item);
    const std::string newName = item->text(0).trimmed().toStdString();

    if (id == kaira::shared::kInvalidEntityId) {
        if (newName.empty()) {
            m_updating = true;
            item->setText(0, QString::fromStdString(m_scene->name));
            m_updating = false;
            return;
        }
        if (m_scene->name == newName) {
            return;
        }
        const std::string oldName = m_scene->name;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new RenameSceneCommand(m_scene, oldName, newName, [this](kaira::shared::EntityId) {
                refreshSceneName();
                Q_EMIT entityChanged(kaira::shared::kInvalidEntityId);
            }));
            return;
        }
        m_scene->name = newName;
        Q_EMIT entityChanged(kaira::shared::kInvalidEntityId);
        Q_EMIT sceneModified();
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
    if (entity->name == newName) {
        return;
    }
    const std::string oldName = entity->name;
    if (m_undoStack != nullptr) {
        m_undoStack->push(new RenameEntityCommand(m_scene, id, oldName, newName, [this](kaira::shared::EntityId targetId) {
            refreshEntityName(targetId);
            Q_EMIT entityChanged(targetId);
        }));
        return;
    }
    entity->name = newName;
    Q_EMIT entityChanged(id);
    Q_EMIT sceneModified();
}

void SceneHierarchyWidget::onCustomContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    const auto id = entityIdFromItem(item);

    QMenu menu(this);
    QMenu *createMenu = menu.addMenu(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Create Entity"));
    populateCreateMenu(createMenu, kaira::shared::kInvalidEntityId);

    if (id != kaira::shared::kInvalidEntityId) {
        QMenu *createChildMenu = menu.addMenu(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Create Child Entity"));
        populateCreateMenu(createChildMenu, id);

        if (m_scene != nullptr) {
            const auto *selectedEntity = m_scene->findEntity(id);
            if (selectedEntity != nullptr) {
                if (const auto *instance = selectedEntity->getComponent<kaira::shared::SceneInstanceComponent>()) {
                    QAction *makeLocalAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18n("Make Local"));
                    connect(makeLocalAction, &QAction::triggered, this, [this, id]() {
                        makeInstanceLocal(id);
                    });

                    QAction *applyOverridesAction = menu.addAction(QIcon::fromTheme(QStringLiteral("document-save")), i18n("Apply Overrides to Source"));
                    applyOverridesAction->setEnabled(!instance->overrides.empty());
                    connect(applyOverridesAction, &QAction::triggered, this, [this, id]() {
                        applyOverridesToSource(id);
                    });
                }
                QAction *saveBranchAction = menu.addAction(QIcon::fromTheme(QStringLiteral("document-save-as")), i18n("Save Branch as Scene..."));
                connect(saveBranchAction, &QAction::triggered, this, [this, id]() {
                    saveBranchAsScene(id);
                });
            }
        }

        QAction *attachScriptAction = menu.addAction(QIcon::fromTheme(QStringLiteral("text-x-lua")), i18n("Attach Script..."));
        connect(attachScriptAction, &QAction::triggered, this, [this, id]() {
            if (m_scene == nullptr) {
                return;
            }
            const QString path = QFileDialog::getOpenFileName(this, i18n("Select Lua Script"), m_projectRoot, i18n("Lua Scripts (*.lua)"));
            if (path.isEmpty()) {
                return;
            }
            QString storedPath = path;
            if (!m_projectRoot.isEmpty()) {
                const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
                const QString canonicalFile = QFileInfo(path).canonicalFilePath();
                const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
                if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
                    KMessageBox::error(this, i18n("Scripts must be located inside the current project folder."), i18n("Attach Script"));
                    return;
                }
                storedPath = relative;
            }
            if (auto *entity = m_scene->findEntity(id)) {
                const auto *existing = entity->getComponent<kaira::shared::ScriptComponent>();
                const std::string oldPath = existing ? existing->scriptPath : std::string();
                const std::string newPath = storedPath.toStdString();
                if (oldPath == newPath) {
                    return;
                }
                if (m_undoStack != nullptr) {
                    m_undoStack->push(new SetScriptCommand(m_scene, id, oldPath, newPath, [this](kaira::shared::EntityId targetId) {
                        Q_EMIT entityChanged(targetId);
                    }));
                } else {
                    entity->setComponent(kaira::shared::ScriptComponent{newPath});
                    Q_EMIT entityChanged(id);
                    Q_EMIT sceneModified();
                }
            }
        });

        if (m_scene != nullptr) {
            if (const auto *entity = m_scene->findEntity(id); entity != nullptr && entity->hasComponent<kaira::shared::ScriptComponent>()) {
                QAction *detachScriptAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-clear")), i18n("Detach Script"));
                connect(detachScriptAction, &QAction::triggered, this, [this, id]() {
                    if (auto *target = m_scene->findEntity(id)) {
                        const auto *existing = target->getComponent<kaira::shared::ScriptComponent>();
                        const std::string oldPath = existing ? existing->scriptPath : std::string();
                        if (m_undoStack != nullptr) {
                            m_undoStack->push(new SetScriptCommand(m_scene, id, oldPath, {}, [this](kaira::shared::EntityId targetId) {
                                Q_EMIT entityChanged(targetId);
                            }));
                        } else {
                            target->removeComponent<kaira::shared::ScriptComponent>();
                            Q_EMIT entityChanged(id);
                            Q_EMIT sceneModified();
                        }
                    }
                });
            }
        }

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

void SceneHierarchyWidget::setUndoStack(QUndoStack *undoStack)
{
    m_undoStack = undoStack;
}

void SceneHierarchyWidget::setProjectRoot(const QString &path)
{
    m_projectRoot = path;
}

void SceneHierarchyWidget::populateCreateMenu(QMenu *menu, kaira::shared::EntityId parentId)
{
    auto addPreset = [this, menu, parentId](const QString &label, std::vector<kaira::shared::ComponentData> components) {
        QAction *action = menu->addAction(label);
        connect(action, &QAction::triggered, this, [this, parentId, label, components = std::move(components)]() mutable {
            createEntityWithParent(parentId, label.toStdString(), std::move(components));
        });
    };

    addPreset(i18n("Entity"), {});
    menu->addSeparator();
    addPreset(i18n("Sprite"), {kaira::shared::SpriteComponent{}});
    addPreset(i18n("Animated Sprite 2D"), {kaira::shared::SpriteComponent{}, kaira::shared::AnimatedSprite2DComponent{}});
    addPreset(i18n("Animation Player"), {kaira::shared::AnimationPlayerComponent{}});
    addPreset(i18n("Camera 2D"), {kaira::shared::Camera2DComponent{}});
    addPreset(i18n("Collider 2D"), {kaira::shared::Collider2DComponent{}});
    addPreset(i18n("Area 2D"), {kaira::shared::Area2DComponent{}});
    addPreset(i18n("Static Body 2D"), {kaira::shared::StaticBody2DComponent{}});
    addPreset(i18n("Animatable Body 2D"), {kaira::shared::AnimatableBody2DComponent{}});
    addPreset(i18n("Character Body 2D"), {kaira::shared::CharacterBody2DComponent{}});
    addPreset(i18n("Rigid Body 2D"), {kaira::shared::RigidBody2DComponent{}});
    addPreset(i18n("Audio Source"), {kaira::shared::AudioSourceComponent{}});
    addPreset(i18n("Scene Instance"), {kaira::shared::SceneInstanceComponent{}});
    addPreset(i18n("Tilemap"), {kaira::shared::TilemapComponent{}});
    addPreset(i18n("Particle Emitter 2D"), {kaira::shared::ParticleEmitter2DComponent{}});
    menu->addSeparator();
    addPreset(i18n("Point Light 2D"), {kaira::shared::PointLight2DComponent{}});
    addPreset(i18n("Directional Light 2D"), {kaira::shared::DirectionalLight2DComponent{}});
    addPreset(i18n("Light Occluder 2D"), {kaira::shared::LightOccluder2DComponent{}});
}

void SceneHierarchyWidget::addChildCollider(kaira::shared::EntityId parentId)
{
    createEntityWithParent(parentId, "Collider 2D", {kaira::shared::Collider2DComponent{}});
}

void SceneHierarchyWidget::makeInstanceLocal(kaira::shared::EntityId instanceRootId)
{
    if (m_scene == nullptr || m_projectRoot.isEmpty()) {
        return;
    }
    auto *instanceRoot = m_scene->findEntity(instanceRootId);
    if (instanceRoot == nullptr || !instanceRoot->hasComponent<kaira::shared::SceneInstanceComponent>()) {
        return;
    }

    const auto loader = [this](const std::string &scenePath, kaira::shared::Scene &outScene) {
        const QString fullPath = QFileInfo(QString::fromStdString(scenePath)).isAbsolute() ? QString::fromStdString(scenePath)
                                                                                           : QDir(m_projectRoot).filePath(QString::fromStdString(scenePath));
        return kaira::shared::loadScene(fullPath.toStdString(), outScene);
    };

    const auto resolveResult = kaira::shared::resolveScene(*m_scene, loader);
    if (!resolveResult.ok) {
        KMessageBox::error(this, i18n("Failed to make scene instance local: %1", QString::fromStdString(resolveResult.error)), i18n("Make Local"));
        return;
    }

    const auto *existingInstance = instanceRoot->getComponent<kaira::shared::SceneInstanceComponent>();
    const kaira::shared::SceneInstanceComponent oldInstance = *existingInstance;
    std::vector<kaira::shared::Entity> addedEntities;

    for (const auto &resolvedEntity : resolveResult.resolved.scene.entities) {
        const auto provIt = resolveResult.resolved.provenance.find(resolvedEntity.id);
        if (provIt == resolveResult.resolved.provenance.end()) {
            continue;
        }
        if (provIt->second.instanceRootId != instanceRootId) {
            continue;
        }
        addedEntities.push_back(resolvedEntity);
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(
            new MakeInstanceLocalCommand(m_scene, instanceRootId, oldInstance, std::move(addedEntities), [this](kaira::shared::EntityId targetId) {
                rebuild();
                selectEntity(targetId);
                Q_EMIT entityChanged(targetId);
            }));
    } else {
        for (const auto &entity : addedEntities) {
            m_scene->entities.push_back(entity);
        }
        instanceRoot->removeComponent<kaira::shared::SceneInstanceComponent>();
        m_scene->syncNextId();
        rebuild();
        selectEntity(instanceRootId);
        Q_EMIT entityChanged(instanceRootId);
        Q_EMIT sceneModified();
    }
}

void SceneHierarchyWidget::applyOverridesToSource(kaira::shared::EntityId instanceRootId)
{
    if (m_scene == nullptr || m_projectRoot.isEmpty()) {
        return;
    }
    auto *instanceRoot = m_scene->findEntity(instanceRootId);
    if (instanceRoot == nullptr) {
        return;
    }
    const auto *existingInstance = instanceRoot->getComponent<kaira::shared::SceneInstanceComponent>();
    if (existingInstance == nullptr || existingInstance->overrides.empty()) {
        return;
    }

    const QString rawPath = QString::fromStdString(existingInstance->scenePath);
    const QString fullPath = QFileInfo(rawPath).isAbsolute() ? rawPath : QDir(m_projectRoot).filePath(rawPath);

    kaira::shared::Scene sourceScene;
    const auto loadResult = kaira::shared::loadScene(fullPath.toStdString(), sourceScene);
    if (!loadResult.ok) {
        KMessageBox::error(this,
                           i18n("Failed to load source scene '%1': %2", rawPath, QString::fromStdString(loadResult.error)),
                           i18n("Apply Overrides to Source"));
        return;
    }

    const kaira::shared::SceneInstanceComponent oldInstance = *existingInstance;
    kaira::shared::SceneInstanceComponent updatedInstance = oldInstance;
    updatedInstance.overrides.clear();

    std::size_t appliedCount = 0;
    std::size_t unappliedCount = 0;
    QStringList unappliedDetails;
    const auto formatPath = [](const std::vector<std::uint64_t> &path) {
        QStringList parts;
        for (const std::uint64_t id : path) {
            parts.append(QString::number(id));
        }
        return parts.join(QLatin1Char('/'));
    };

    for (const auto &entityOverride : oldInstance.overrides) {
        if (entityOverride.targetPath.empty()
            || (entityOverride.properties.empty() && entityOverride.removedComponents.empty() && entityOverride.addedComponents.empty())) {
            continue;
        }
        const QString pathLabel = formatPath(entityOverride.targetPath);
        auto *target = sourceScene.findEntity(entityOverride.targetPath.front());
        if (target == nullptr) {
            updatedInstance.overrides.push_back(entityOverride);
            const std::size_t count = entityOverride.properties.size() + entityOverride.removedComponents.size() + entityOverride.addedComponents.size();
            unappliedCount += count;
            unappliedDetails.append(i18n("%1: target entity not found (%2 override(s))", pathLabel, static_cast<qulonglong>(count)));
            continue;
        }

        if (entityOverride.targetPath.size() == 1) {
            kaira::shared::EntityOverride unapplied;
            unapplied.targetPath = entityOverride.targetPath;
            for (const auto &typeName : entityOverride.removedComponents) {
                if (kaira::shared::removeComponentByTypeName(*target, typeName)) {
                    ++appliedCount;
                } else {
                    unapplied.removedComponents.push_back(typeName);
                    ++unappliedCount;
                    unappliedDetails.append(i18n("%1: remove '%2' did not match", pathLabel, QString::fromStdString(typeName)));
                }
            }
            for (const auto &comp : entityOverride.addedComponents) {
                kaira::shared::setComponentFromData(*target, comp);
                ++appliedCount;
            }
            for (const auto &prop : entityOverride.properties) {
                if (kaira::shared::applyPropertyOverride(*target, prop)) {
                    ++appliedCount;
                } else {
                    unapplied.properties.push_back(prop);
                    ++unappliedCount;
                    unappliedDetails.append(i18n("%1: property '%2' did not apply", pathLabel, QString::fromStdString(prop.property)));
                }
            }
            if (!unapplied.properties.empty() || !unapplied.removedComponents.empty() || !unapplied.addedComponents.empty()) {
                updatedInstance.overrides.push_back(std::move(unapplied));
            }
            continue;
        }

        auto *nestedInstance = target->getComponent<kaira::shared::SceneInstanceComponent>();
        if (nestedInstance == nullptr) {
            updatedInstance.overrides.push_back(entityOverride);
            const std::size_t count = entityOverride.properties.size() + entityOverride.removedComponents.size() + entityOverride.addedComponents.size();
            unappliedCount += count;
            unappliedDetails.append(i18n("%1: target is not a nested scene instance (%2 override(s))", pathLabel, static_cast<qulonglong>(count)));
            continue;
        }

        const std::vector<kaira::shared::EntityId> nestedPath(entityOverride.targetPath.begin() + 1, entityOverride.targetPath.end());
        auto nestedIt = std::find_if(nestedInstance->overrides.begin(), nestedInstance->overrides.end(), [&nestedPath](const kaira::shared::EntityOverride &o) {
            return o.targetPath == nestedPath;
        });
        if (nestedIt == nestedInstance->overrides.end()) {
            nestedInstance->overrides.push_back({nestedPath, {}, {}, {}});
            nestedIt = nestedInstance->overrides.end() - 1;
        }
        for (const auto &typeName : entityOverride.removedComponents) {
            if (std::find(nestedIt->removedComponents.begin(), nestedIt->removedComponents.end(), typeName) == nestedIt->removedComponents.end()) {
                nestedIt->removedComponents.push_back(typeName);
            }
            ++appliedCount;
        }
        for (const auto &comp : entityOverride.addedComponents) {
            nestedIt->addedComponents.push_back(comp);
            ++appliedCount;
        }
        for (const auto &prop : entityOverride.properties) {
            auto propIt = std::find_if(nestedIt->properties.begin(), nestedIt->properties.end(), [&prop](const kaira::shared::PropertyOverride &p) {
                return p.property == prop.property;
            });
            if (propIt != nestedIt->properties.end()) {
                propIt->value = prop.value;
            } else {
                nestedIt->properties.push_back(prop);
            }
            ++appliedCount;
        }
    }

    if (appliedCount == 0) {
        const QString details = unappliedDetails.isEmpty() ? QString() : QStringLiteral("\n\n") + unappliedDetails.join(QLatin1Char('\n'));
        KMessageBox::information(this,
                                 i18n("No matching overrides could be applied to '%1'.%2", rawPath, details),
                                 i18n("Apply Overrides to Source"));
        return;
    }

    const auto saveResult = kaira::shared::saveScene(sourceScene, fullPath.toStdString());
    if (!saveResult.ok) {
        KMessageBox::error(this,
                           i18n("Failed to save source scene '%1': %2", rawPath, QString::fromStdString(saveResult.error)),
                           i18n("Apply Overrides to Source"));
        return;
    }

    if (unappliedCount > 0) {
        KMessageBox::information(this,
                                 i18n("Applied %1 override(s) to '%2'. %3 override(s) remained on this instance:\n\n%4",
                                      static_cast<qulonglong>(appliedCount),
                                      rawPath,
                                      static_cast<qulonglong>(unappliedCount),
                                      unappliedDetails.join(QLatin1Char('\n'))),
                                 i18n("Apply Overrides to Source"));
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         instanceRootId,
                                                                                         oldInstance,
                                                                                         updatedInstance,
                                                                                         i18n("Apply Overrides to Source"),
                                                                                         [this](kaira::shared::EntityId targetId) {
                                                                                             rebuild();
                                                                                             selectEntity(targetId);
                                                                                             Q_EMIT entityChanged(targetId);
                                                                                         }));
    } else {
        instanceRoot->setComponent(updatedInstance);
        rebuild();
        selectEntity(instanceRootId);
        Q_EMIT entityChanged(instanceRootId);
        Q_EMIT sceneModified();
    }
}

void SceneHierarchyWidget::saveBranchAsScene(kaira::shared::EntityId rootId)
{
    if (m_scene == nullptr || m_projectRoot.isEmpty()) {
        return;
    }
    const auto *rootEntity = m_scene->findEntity(rootId);
    if (rootEntity == nullptr) {
        return;
    }

    const QString defaultFile = QDir(m_projectRoot).filePath(QString::fromStdString(rootEntity->name) + QStringLiteral(".kscene"));
    QString savePath = QFileDialog::getSaveFileName(this, i18n("Save Branch as Scene"), defaultFile, i18n("Kaira Scenes (*.kscene)"));
    if (savePath.isEmpty()) {
        return;
    }
    if (!savePath.endsWith(QStringLiteral(".kscene"), Qt::CaseInsensitive)) {
        savePath += QStringLiteral(".kscene");
    }

    const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
    const QString canonicalDir = QFileInfo(QFileInfo(savePath).absolutePath()).canonicalFilePath();
    const QString relativeDir = QDir(canonicalRoot).relativeFilePath(canonicalDir);
    if (canonicalDir.isEmpty() || relativeDir.startsWith(QStringLiteral("..")) || QFileInfo(relativeDir).isAbsolute()) {
        KMessageBox::error(this, i18n("Saved scenes must be located inside the current project folder."), i18n("Save Branch as Scene"));
        return;
    }
    const QString storedPath =
        (relativeDir == QStringLiteral(".")) ? QFileInfo(savePath).fileName() : QDir(relativeDir).filePath(QFileInfo(savePath).fileName());

    // collect the root and all descendants in breadth-first order
    std::vector<kaira::shared::Entity> oldSubtree;
    std::vector<kaira::shared::EntityId> pendingIds{rootId};
    for (std::size_t i = 0; i < pendingIds.size(); ++i) {
        const auto currentId = pendingIds[i];
        const auto *entity = m_scene->findEntity(currentId);
        if (entity == nullptr) {
            continue;
        }
        oldSubtree.push_back(*entity);
        for (const auto &candidate : m_scene->entities) {
            if (candidate.parent == currentId) {
                pendingIds.push_back(candidate.id);
            }
        }
    }
    if (oldSubtree.empty()) {
        return;
    }

    std::size_t rootIndex = 0;
    for (std::size_t i = 0; i < m_scene->entities.size(); ++i) {
        if (m_scene->entities[i].id == rootId) {
            rootIndex = i;
            break;
        }
    }

    kaira::shared::Scene extracted;
    extracted.name = QFileInfo(savePath).completeBaseName().toStdString();
    QHash<kaira::shared::EntityId, kaira::shared::EntityId> oldToNewId;
    for (const auto &src : oldSubtree) {
        auto &dst = extracted.createEntity(src.name);
        dst.components = src.components;
        dst.signalConnections = src.signalConnections;
        dst.transform = (src.id == rootId) ? kaira::shared::Transform{} : src.transform;
        oldToNewId.insert(src.id, dst.id);
    }

    for (std::size_t i = 0; i < oldSubtree.size(); ++i) {
        const auto &src = oldSubtree[i];
        auto &dst = extracted.entities[i];
        if (src.id == rootId) {
            dst.parent = kaira::shared::kInvalidEntityId;
        } else {
            const auto parentIt = oldToNewId.constFind(src.parent);
            dst.parent = (parentIt != oldToNewId.constEnd()) ? parentIt.value() : kaira::shared::kInvalidEntityId;
        }

        std::erase_if(dst.signalConnections, [&oldToNewId](kaira::shared::SignalConnection &conn) {
            const auto targetIt = oldToNewId.constFind(conn.target);
            if (targetIt == oldToNewId.constEnd()) {
                return true;
            }
            conn.target = targetIt.value();
            return false;
        });

        if (auto *player = dst.getComponent<kaira::shared::AnimationPlayerComponent>()) {
            for (auto &clip : player->clips) {
                std::erase_if(clip.tracks, [&oldToNewId](kaira::shared::PropertyAnimationTrack &track) {
                    if (track.targetEntityId == kaira::shared::kInvalidEntityId) {
                        return false;
                    }
                    const auto targetIt = oldToNewId.constFind(track.targetEntityId);
                    if (targetIt == oldToNewId.constEnd()) {
                        return true;
                    }
                    track.targetEntityId = targetIt.value();
                    return false;
                });
            }
        }
    }

    const auto saveResult = kaira::shared::saveScene(extracted, savePath.toStdString());
    if (!saveResult.ok) {
        KMessageBox::error(this, i18n("Failed to save branch as scene: %1", QString::fromStdString(saveResult.error)), i18n("Save Branch as Scene"));
        return;
    }

    kaira::shared::Entity newInstanceRoot;
    newInstanceRoot.id = rootEntity->id;
    newInstanceRoot.name = rootEntity->name;
    newInstanceRoot.parent = rootEntity->parent;
    newInstanceRoot.transform = rootEntity->transform;
    kaira::shared::SceneInstanceComponent instance;
    instance.scenePath = storedPath.toStdString();
    newInstanceRoot.components.emplace_back(std::move(instance));

    if (m_undoStack != nullptr) {
        m_undoStack->push(new ReplaceBranchWithInstanceCommand(m_scene,
                                                               rootId,
                                                               std::move(oldSubtree),
                                                               std::move(newInstanceRoot),
                                                               rootIndex,
                                                               [this](kaira::shared::EntityId targetId) {
                                                                   rebuild();
                                                                   selectEntity(targetId);
                                                                   Q_EMIT entityChanged(targetId);
                                                               }));
    } else {
        m_scene->removeEntity(rootId);
        const std::size_t insertPos = std::min(rootIndex, m_scene->entities.size());
        m_scene->entities.insert(m_scene->entities.begin() + static_cast<std::ptrdiff_t>(insertPos), std::move(newInstanceRoot));
        m_scene->syncNextId();
        rebuild();
        selectEntity(rootId);
        Q_EMIT entityChanged(rootId);
        Q_EMIT sceneModified();
    }
}

void SceneHierarchyWidget::onCreateEntity()
{
    createEntityWithParent(kaira::shared::kInvalidEntityId, i18n("Entity").toStdString());
}

void SceneHierarchyWidget::onCreateChildEntity()
{
    createEntityWithParent(selectedEntityId(), i18n("Entity").toStdString());
}

void SceneHierarchyWidget::createEntityWithParent(kaira::shared::EntityId parentId,
                                                  const std::string &name,
                                                  std::vector<kaira::shared::ComponentData> initialComponents)
{
    if (m_scene == nullptr) {
        return;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new CreateEntityCommand(
            m_scene,
            name,
            parentId,
            [this](kaira::shared::EntityId targetId) {
                rebuild();
                if (targetId != kaira::shared::kInvalidEntityId) {
                    if (QTreeWidgetItem *item = findItemById(targetId)) {
                        m_tree->setCurrentItem(item);
                    }
                }
                Q_EMIT entitySelected(targetId);
            },
            std::move(initialComponents)));
    } else {
        auto &entity = m_scene->createEntity(name, parentId);
        entity.components = std::move(initialComponents);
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
                                          kaira::shared::EntityId beforeId,
                                          bool keepWorldTransform)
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
                oldBeforeId = entityIdFromItem(parentItem->child(nextIndex));
            }
        }
    }
    if (oldParentId == newParentId && oldBeforeId == beforeId) {
        return;
    }

    const kaira::shared::Transform oldTransform = entity->transform;
    kaira::shared::Transform newTransform = oldTransform;
    if (keepWorldTransform && oldParentId != newParentId) {
        const kaira::shared::Mat3 oldWorld = m_scene->worldMatrix(entityId);
        const kaira::shared::Mat3 newParentWorld =
            (newParentId != kaira::shared::kInvalidEntityId) ? m_scene->worldMatrix(newParentId) : kaira::shared::Mat3(1.0f);
        if (std::abs(glm::determinant(newParentWorld)) > 1e-8f) {
            newTransform = kaira::shared::Transform::fromMatrix(glm::inverse(newParentWorld) * oldWorld);
        }
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new ReparentEntityCommand(m_scene,
                                                    entityId,
                                                    oldParentId,
                                                    newParentId,
                                                    oldBeforeId,
                                                    beforeId,
                                                    oldTransform,
                                                    newTransform,
                                                    [this](kaira::shared::EntityId targetId) {
                                                        rebuild();
                                                        if (QTreeWidgetItem *item = findItemById(targetId)) {
                                                            m_tree->setCurrentItem(item);
                                                        }
                                                        Q_EMIT entitySelected(targetId);
                                                        Q_EMIT entityChanged(targetId);
                                                    }));
    } else if (m_scene->moveEntity(entityId, newParentId, beforeId, keepWorldTransform)) {
        rebuild();
        if (QTreeWidgetItem *item = findItemById(entityId)) {
            m_tree->setCurrentItem(item);
        }
        Q_EMIT entitySelected(entityId);
        Q_EMIT entityChanged(entityId);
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
        if (entityIdFromItem(*it) == id) {
            return *it;
        }
        ++it;
    }
    return nullptr;
}
