// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "inspectorwidget.h"
#include "undocommands.h"

#include <KLocalizedString>
#include <KMessageBox>

#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

InspectorWidget::InspectorWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent)
    : QWidget(parent)
    , m_scene(scene)
    , m_undoStack(undoStack)
{
    auto *rootLayout = new QVBoxLayout(this);

    m_emptyLabel = new QLabel(i18n("No object selected"), this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setEnabled(false);
    rootLayout->addWidget(m_emptyLabel);

    m_editorContainer = new QWidget(this);
    m_form = new QFormLayout(m_editorContainer);
    m_form->setContentsMargins(4, 4, 4, 4);

    m_nameEdit = new QLineEdit(m_editorContainer);
    m_form->addRow(i18n("Name"), m_nameEdit);

    m_idLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("ID"), m_idLabel);

    m_parentLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("Parent"), m_parentLabel);

    m_entityCountLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("Nodes"), m_entityCountLabel);

    auto makeVec2Row = [this](QDoubleSpinBox *&x, QDoubleSpinBox *&y, double defaultVal, double step) {
        auto *row = new QWidget(m_editorContainer);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        x = createSpinBox(defaultVal, step);
        y = createSpinBox(defaultVal, step);
        rowLayout->addWidget(x);
        rowLayout->addWidget(y);
        return row;
    };

    m_posRow = makeVec2Row(m_posX, m_posY, 0.0, 0.1);
    m_form->addRow(i18n("Position"), m_posRow);

    m_rot = createSpinBox(0.0, 1.0);
    m_form->addRow(i18n("Rotation"), m_rot);

    m_scaleRow = makeVec2Row(m_scaleX, m_scaleY, 1.0, 0.1);
    m_form->addRow(i18n("Scale"), m_scaleRow);

    m_scriptRow = new QWidget(m_editorContainer);
    auto *scriptLayout = new QHBoxLayout(m_scriptRow);
    scriptLayout->setContentsMargins(0, 0, 0, 0);
    m_scriptEdit = new QLineEdit(m_scriptRow);
    m_scriptEdit->setPlaceholderText(i18n("scripts/player.lua"));
    auto *browseButton = new QToolButton(m_scriptRow);
    browseButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseButton->setToolTip(i18n("Browse Lua script"));
    auto *openButton = new QToolButton(m_scriptRow);
    openButton->setIcon(QIcon::fromTheme(QStringLiteral("document-edit")));
    openButton->setToolTip(i18n("Open script in editor"));
    auto *clearButton = new QToolButton(m_scriptRow);
    clearButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear")));
    clearButton->setToolTip(i18n("Remove script"));
    scriptLayout->addWidget(m_scriptEdit);
    scriptLayout->addWidget(browseButton);
    scriptLayout->addWidget(openButton);
    scriptLayout->addWidget(clearButton);
    m_form->addRow(i18n("Script"), m_scriptRow);

    rootLayout->addWidget(m_editorContainer);
    rootLayout->addStretch();

    connect(m_nameEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onNameEdited);
    connect(m_scriptEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onScriptEdited);
    connect(browseButton, &QToolButton::clicked, this, &InspectorWidget::onBrowseScript);
    connect(openButton, &QToolButton::clicked, this, &InspectorWidget::onOpenScript);
    connect(clearButton, &QToolButton::clicked, this, &InspectorWidget::onClearScript);

    const auto connectSpin = [this](QDoubleSpinBox *box) {
        connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTransformEdited);
    };
    connectSpin(m_posX);
    connectSpin(m_posY);
    connectSpin(m_rot);
    connectSpin(m_scaleX);
    connectSpin(m_scaleY);

    applyMode(Mode::None);
}

QDoubleSpinBox *InspectorWidget::createSpinBox(double value, double step)
{
    auto *box = new QDoubleSpinBox(m_editorContainer);
    box->setRange(-100000.0, 100000.0);
    box->setDecimals(3);
    box->setSingleStep(step);
    box->setValue(value);
    return box;
}

void InspectorWidget::applyMode(Mode mode)
{
    m_mode = mode;
    const bool visible = mode != Mode::None;
    m_emptyLabel->setVisible(!visible);
    m_editorContainer->setVisible(visible);

    if (!visible) {
        return;
    }

    const bool isEntity = mode == Mode::Entity;
    const bool isScene = mode == Mode::Scene;
    m_form->setRowVisible(m_idLabel, isEntity);
    m_form->setRowVisible(m_parentLabel, isEntity);
    m_form->setRowVisible(m_posRow, isEntity);
    m_form->setRowVisible(m_rot, isEntity);
    m_form->setRowVisible(m_scaleRow, isEntity);
    m_form->setRowVisible(m_scriptRow, isEntity);
    m_form->setRowVisible(m_entityCountLabel, isScene);
}

void InspectorWidget::setProjectRoot(const QString &path)
{
    m_projectRoot = path;
}

void InspectorWidget::setEntity(kaira::shared::EntityId id)
{
    m_entityId = id;
    if (m_scene == nullptr || id == kaira::shared::kInvalidEntityId) {
        applyMode(Mode::None);
        return;
    }

    const auto *entity = m_scene->findEntity(id);
    if (entity == nullptr) {
        m_entityId = kaira::shared::kInvalidEntityId;
        applyMode(Mode::None);
        return;
    }

    m_updating = true;
    m_nameEdit->setText(QString::fromStdString(entity->name));
    m_idLabel->setText(QString::number(entity->id));

    if (entity->parent == kaira::shared::kInvalidEntityId) {
        m_parentLabel->setText(i18n("None"));
    } else if (const auto *parent = m_scene->findEntity(entity->parent)) {
        m_parentLabel->setText(QString::fromStdString(parent->name));
    } else {
        m_parentLabel->setText(i18n("None"));
    }

    const auto &p = entity->transform.position;
    m_posX->setValue(p.x);
    m_posY->setValue(p.y);

    m_rot->setValue(glm::degrees(entity->transform.rotation));

    const auto &s = entity->transform.scale;
    m_scaleX->setValue(s.x);
    m_scaleY->setValue(s.y);

    const auto *script = entity->getComponent<kaira::shared::ScriptComponent>();
    m_scriptEdit->setText(script ? QString::fromStdString(script->scriptPath) : QString());
    m_updating = false;

    applyMode(Mode::Entity);
}

void InspectorWidget::setSceneSelected()
{
    m_entityId = kaira::shared::kInvalidEntityId;
    if (m_scene == nullptr) {
        applyMode(Mode::None);
        return;
    }

    m_updating = true;
    m_nameEdit->setText(QString::fromStdString(m_scene->name));
    m_entityCountLabel->setText(QString::number(m_scene->entities.size()));
    m_updating = false;

    applyMode(Mode::Scene);
}

void InspectorWidget::refreshEntity(kaira::shared::EntityId id)
{
    if (m_mode == Mode::Entity && id == m_entityId) {
        setEntity(id);
    } else if (m_mode == Mode::Scene) {
        setSceneSelected();
    }
}

void InspectorWidget::refresh()
{
    if (m_mode == Mode::Scene) {
        setSceneSelected();
    } else if (m_mode == Mode::Entity) {
        setEntity(m_entityId);
    }
}

void InspectorWidget::onNameEdited()
{
    if (m_updating || m_scene == nullptr || m_mode == Mode::None) {
        return;
    }

    const std::string newName = m_nameEdit->text().trimmed().toStdString();

    if (m_mode == Mode::Scene) {
        if (newName.empty()) {
            m_updating = true;
            m_nameEdit->setText(QString::fromStdString(m_scene->name));
            m_updating = false;
            return;
        }
        if (m_scene->name == newName) {
            return;
        }
        const std::string oldName = m_scene->name;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new RenameSceneCommand(m_scene, oldName, newName, [this](kaira::shared::EntityId) {
                if (m_mode == Mode::Scene) {
                    setSceneSelected();
                }
                Q_EMIT sceneRenamed();
            }));
            return;
        }
        m_scene->name = newName;
        Q_EMIT sceneRenamed();
        Q_EMIT sceneModified();
        return;
    }

    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    if (newName.empty()) {
        m_updating = true;
        m_nameEdit->setText(QString::fromStdString(entity->name));
        m_updating = false;
        return;
    }
    if (entity->name == newName) {
        return;
    }
    const std::string oldName = entity->name;
    if (m_undoStack != nullptr) {
        m_undoStack->push(new RenameEntityCommand(m_scene, m_entityId, oldName, newName, [this](kaira::shared::EntityId targetId) {
            refreshEntity(targetId);
            Q_EMIT entityRenamed(targetId);
        }));
        return;
    }
    entity->name = newName;
    Q_EMIT entityRenamed(m_entityId);
    Q_EMIT sceneModified();
}

void InspectorWidget::onTransformEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    const kaira::shared::Transform oldTransform = entity->transform;
    kaira::shared::Transform newTransform;
    newTransform.position = {
        static_cast<float>(m_posX->value()),
        static_cast<float>(m_posY->value()),
    };
    newTransform.rotation = glm::radians(static_cast<float>(m_rot->value()));
    newTransform.scale = {
        static_cast<float>(m_scaleX->value()),
        static_cast<float>(m_scaleY->value()),
    };

    if (oldTransform.position == newTransform.position && oldTransform.rotation == newTransform.rotation
        && oldTransform.scale == newTransform.scale) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetTransformCommand(m_scene, m_entityId, oldTransform, newTransform, [this](kaira::shared::EntityId targetId) {
            refreshEntity(targetId);
        }));
    } else {
        entity->transform = newTransform;
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onScriptEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    const std::string newPath = m_scriptEdit->text().trimmed().toStdString();
    const auto *existing = entity->getComponent<kaira::shared::ScriptComponent>();
    const std::string oldPath = existing ? existing->scriptPath : std::string();
    if (oldPath == newPath) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetScriptCommand(m_scene, m_entityId, oldPath, newPath, [this](kaira::shared::EntityId targetId) {
            refreshEntity(targetId);
        }));
    } else {
        if (newPath.empty()) {
            entity->removeComponent<kaira::shared::ScriptComponent>();
        } else {
            entity->setComponent(kaira::shared::ScriptComponent{newPath});
        }
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onBrowseScript()
{
    const QString path = QFileDialog::getOpenFileName(this,
                                                      i18n("Select Lua Script"),
                                                      m_projectRoot,
                                                      i18n("Lua Scripts (*.lua)"));
    if (path.isEmpty()) {
        return;
    }
    QString storedPath = path;
    if (!m_projectRoot.isEmpty()) {
        const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
            KMessageBox::error(this,
                               i18n("Scripts must be located inside the current project folder."),
                               i18n("Select Lua Script"));
            return;
        }
        storedPath = relative;
    }
    m_scriptEdit->setText(storedPath);
    onScriptEdited();
}

void InspectorWidget::onClearScript()
{
    m_scriptEdit->clear();
    onScriptEdited();
}

void InspectorWidget::onOpenScript()
{
    const QString path = m_scriptEdit->text().trimmed();
    if (!path.isEmpty()) {
        Q_EMIT openScriptRequested(path);
    }
}
