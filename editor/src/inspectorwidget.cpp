// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "inspectorwidget.h"
#include "undocommands.h"

#include <KLocalizedString>

#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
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
    m_form->addRow(i18n("Entities"), m_entityCountLabel);

    auto makeVec2Row = [this](QDoubleSpinBox *&x, QDoubleSpinBox *&y, double defaultVal, double step) {
        auto *row = new QWidget(m_editorContainer);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        x = createSpinBox(defaultVal, step);
        y = createSpinBox(defaultVal, step);
        h->addWidget(x);
        h->addWidget(y);
        return row;
    };

    m_posRow = makeVec2Row(m_posX, m_posY, 0.0, 0.1);
    m_form->addRow(i18n("Position"), m_posRow);

    m_rot = createSpinBox(0.0, 1.0);
    m_form->addRow(i18n("Rotation"), m_rot);

    m_scaleRow = makeVec2Row(m_scaleX, m_scaleY, 1.0, 0.1);
    m_form->addRow(i18n("Scale"), m_scaleRow);

    rootLayout->addWidget(m_editorContainer);
    rootLayout->addStretch();

    connect(m_nameEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onNameEdited);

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
    m_form->setRowVisible(m_entityCountLabel, isScene);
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
        if (m_scene->name != newName) {
            const std::string oldName = m_scene->name;
            if (m_undoStack != nullptr) {
                m_undoStack->push(new RenameSceneCommand(m_scene, oldName, newName, [this](kaira::shared::EntityId) {
                    if (m_mode == Mode::Scene) {
                        setSceneSelected();
                    }
                    Q_EMIT sceneRenamed();
                }));
            } else {
                m_scene->name = newName;
                Q_EMIT sceneRenamed();
                Q_EMIT sceneModified();
            }
        }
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
    if (entity->name != newName) {
        const std::string oldName = entity->name;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new RenameEntityCommand(m_scene, m_entityId, oldName, newName, [this](kaira::shared::EntityId targetId) {
                refreshEntity(targetId);
                Q_EMIT entityRenamed(targetId);
            }));
        } else {
            entity->name = newName;
            Q_EMIT entityRenamed(m_entityId);
            Q_EMIT sceneModified();
        }
    }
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
