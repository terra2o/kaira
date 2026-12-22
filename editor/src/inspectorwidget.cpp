// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "inspectorwidget.h"

#include <KLocalizedString>

#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

#include <limits>

InspectorWidget::InspectorWidget(kaira::shared::Scene *scene, QWidget *parent)
    : QWidget(parent)
    , m_scene(scene)
{
    auto *rootLayout = new QVBoxLayout(this);

    m_emptyLabel = new QLabel(i18n("No object selected"), this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setEnabled(false);
    rootLayout->addWidget(m_emptyLabel);

    m_editorContainer = new QWidget(this);
    auto *form = new QFormLayout(m_editorContainer);
    form->setContentsMargins(4, 4, 4, 4);

    m_nameEdit = new QLineEdit(m_editorContainer);
    form->addRow(i18n("Name"), m_nameEdit);

    auto makeVec3Row = [this](QDoubleSpinBox *&x, QDoubleSpinBox *&y, QDoubleSpinBox *&z, double defaultVal, double step) {
        auto *row = new QWidget(m_editorContainer);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        x = createSpinBox(defaultVal, step);
        y = createSpinBox(defaultVal, step);
        z = createSpinBox(defaultVal, step);
        h->addWidget(x);
        h->addWidget(y);
        h->addWidget(z);
        return row;
    };

    form->addRow(i18n("Position"), makeVec3Row(m_posX, m_posY, m_posZ, 0.0, 0.1));
    form->addRow(i18n("Rotation"), makeVec3Row(m_rotX, m_rotY, m_rotZ, 0.0, 1.0));
    form->addRow(i18n("Scale"), makeVec3Row(m_scaleX, m_scaleY, m_scaleZ, 1.0, 0.1));

    rootLayout->addWidget(m_editorContainer);
    rootLayout->addStretch();

    connect(m_nameEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onNameEdited);

    const auto connectSpin = [this](QDoubleSpinBox *box) {
        connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTransformEdited);
    };
    connectSpin(m_posX);
    connectSpin(m_posY);
    connectSpin(m_posZ);
    connectSpin(m_rotX);
    connectSpin(m_rotY);
    connectSpin(m_rotZ);
    connectSpin(m_scaleX);
    connectSpin(m_scaleY);
    connectSpin(m_scaleZ);

    setEditorVisible(false);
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

void InspectorWidget::setEditorVisible(bool visible)
{
    m_emptyLabel->setVisible(!visible);
    m_editorContainer->setVisible(visible);
}

void InspectorWidget::setEntity(kaira::shared::EntityId id)
{
    m_entityId = id;
    if (m_scene == nullptr || id == kaira::shared::kInvalidEntityId) {
        setEditorVisible(false);
        return;
    }

    const auto *entity = m_scene->findEntity(id);
    if (entity == nullptr) {
        m_entityId = kaira::shared::kInvalidEntityId;
        setEditorVisible(false);
        return;
    }

    m_updating = true;
    m_nameEdit->setText(QString::fromStdString(entity->name));

    const auto &p = entity->transform.position;
    m_posX->setValue(p.x);
    m_posY->setValue(p.y);
    m_posZ->setValue(p.z);

    const auto eulerDeg = glm::degrees(glm::eulerAngles(entity->transform.rotation));
    m_rotX->setValue(eulerDeg.x);
    m_rotY->setValue(eulerDeg.y);
    m_rotZ->setValue(eulerDeg.z);

    const auto &s = entity->transform.scale;
    m_scaleX->setValue(s.x);
    m_scaleY->setValue(s.y);
    m_scaleZ->setValue(s.z);
    m_updating = false;

    setEditorVisible(true);
}

void InspectorWidget::onNameEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const std::string newName = m_nameEdit->text().trimmed().toStdString();
    if (newName.empty()) {
        m_updating = true;
        m_nameEdit->setText(QString::fromStdString(entity->name));
        m_updating = false;
        return;
    }
    if (entity->name != newName) {
        entity->name = newName;
        Q_EMIT entityRenamed(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onTransformEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    entity->transform.position = {
        static_cast<float>(m_posX->value()),
        static_cast<float>(m_posY->value()),
        static_cast<float>(m_posZ->value()),
    };

    const kaira::shared::Vec3 eulerRad = glm::radians(kaira::shared::Vec3{
        static_cast<float>(m_rotX->value()),
        static_cast<float>(m_rotY->value()),
        static_cast<float>(m_rotZ->value()),
    });
    entity->transform.rotation = kaira::shared::Quat(eulerRad);

    entity->transform.scale = {
        static_cast<float>(m_scaleX->value()),
        static_cast<float>(m_scaleY->value()),
        static_cast<float>(m_scaleZ->value()),
    };

    Q_EMIT sceneModified();
}
