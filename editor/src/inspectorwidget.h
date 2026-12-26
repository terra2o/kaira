// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <QWidget>

class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QUndoStack;

class InspectorWidget : public QWidget
{
    Q_OBJECT

public:
    explicit InspectorWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent = nullptr);

    void setEntity(kaira::shared::EntityId id);
    void setProjectRoot(const QString &path);
    void setSceneSelected();
    void refreshEntity(kaira::shared::EntityId id);
    void refresh();

Q_SIGNALS:
    void entityRenamed(kaira::shared::EntityId id);
    void sceneRenamed();
    void sceneModified();
    void openScriptRequested(const QString &scriptPath);

private Q_SLOTS:
    void onNameEdited();
    void onTransformEdited();
    void onScriptEdited();
    void onBrowseScript();
    void onClearScript();
    void onOpenScript();

private:
    enum class Mode {
        None,
        Scene,
        Entity,
    };

    QDoubleSpinBox *createSpinBox(double value, double step = 0.1);
    void applyMode(Mode mode);

    kaira::shared::Scene *m_scene = nullptr;
    QUndoStack *m_undoStack = nullptr;
    QString m_projectRoot;
    Mode m_mode = Mode::None;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;

    QLabel *m_emptyLabel = nullptr;
    QWidget *m_editorContainer = nullptr;
    QFormLayout *m_form = nullptr;
    QLineEdit *m_nameEdit = nullptr;

    QLabel *m_idLabel = nullptr;
    QLabel *m_parentLabel = nullptr;
    QLabel *m_entityCountLabel = nullptr;

    QWidget *m_posRow = nullptr;
    QDoubleSpinBox *m_posX = nullptr;
    QDoubleSpinBox *m_posY = nullptr;

    QDoubleSpinBox *m_rot = nullptr;

    QWidget *m_scaleRow = nullptr;
    QDoubleSpinBox *m_scaleX = nullptr;
    QDoubleSpinBox *m_scaleY = nullptr;

    QWidget *m_scriptRow = nullptr;
    QLineEdit *m_scriptEdit = nullptr;

    bool m_updating = false;
};
