// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <QWidget>

class QDoubleSpinBox;
class QLabel;
class QLineEdit;

class InspectorWidget : public QWidget
{
    Q_OBJECT

public:
    explicit InspectorWidget(kaira::shared::Scene *scene, QWidget *parent = nullptr);

    void setEntity(kaira::shared::EntityId id);

Q_SIGNALS:
    void entityRenamed(kaira::shared::EntityId id);
    void sceneModified();

private Q_SLOTS:
    void onNameEdited();
    void onTransformEdited();

private:
    QDoubleSpinBox *createSpinBox(double value, double step = 0.1);
    void setEditorVisible(bool visible);

    kaira::shared::Scene *m_scene = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;

    QLabel *m_emptyLabel = nullptr;
    QWidget *m_editorContainer = nullptr;
    QLineEdit *m_nameEdit = nullptr;

    QDoubleSpinBox *m_posX = nullptr;
    QDoubleSpinBox *m_posY = nullptr;
    QDoubleSpinBox *m_posZ = nullptr;

    QDoubleSpinBox *m_rotX = nullptr;
    QDoubleSpinBox *m_rotY = nullptr;
    QDoubleSpinBox *m_rotZ = nullptr;

    QDoubleSpinBox *m_scaleX = nullptr;
    QDoubleSpinBox *m_scaleY = nullptr;
    QDoubleSpinBox *m_scaleZ = nullptr;

    bool m_updating = false;
};
