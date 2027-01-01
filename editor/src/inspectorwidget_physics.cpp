// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "atlasregiondialog.h"
#include "inspectorwidget.h"
#include "undocommands.h"

#include <kaira/runtime/script_engine.hpp>
#include <kaira/shared/scene_resolver.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KColorButton>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KMessageBox>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QTransform>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_set>

void InspectorWidget::onAreaEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::Area2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::Area2DComponent oldVal = *existing;
    kaira::shared::Area2DComponent newVal = oldVal;
    newVal.monitoring = m_areaMonitoring->isChecked();
    newVal.monitorable = m_areaMonitorable->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::Area2DComponent>(m_scene,
                                                                                  m_entityId,
                                                                                  oldVal,
                                                                                  newVal,
                                                                                  i18n("Edit Area 2D"),
                                                                                  [this](kaira::shared::EntityId targetId) {
                                                                                      refreshEntity(targetId);
                                                                                  }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onCharacterBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::CharacterBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::CharacterBody2DComponent oldVal = *existing;
    kaira::shared::CharacterBody2DComponent newVal = oldVal;
    newVal.motionMode = static_cast<kaira::shared::CharacterBody2DMotionMode>(m_cbMotionMode->currentData().toInt());
    newVal.upDirection.x = static_cast<float>(m_cbUpX->value());
    newVal.upDirection.y = static_cast<float>(m_cbUpY->value());
    newVal.floorMaxAngle = static_cast<float>(m_cbFloorMaxAngle->value());
    newVal.floorSnapLength = static_cast<float>(m_cbFloorSnapLength->value());
    newVal.wallMinSlideAngle = static_cast<float>(m_cbWallMinSlideAngle->value());
    newVal.safeMargin = static_cast<float>(m_cbSafeMargin->value());
    newVal.floorStopOnSlope = m_cbFloorStopOnSlope->isChecked();
    newVal.slideOnCeiling = m_cbSlideOnCeiling->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::CharacterBody2DComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           oldVal,
                                                                                           newVal,
                                                                                           i18n("Edit Character Body 2D"),
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                           }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onStaticBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::StaticBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::StaticBody2DComponent oldVal = *existing;
    kaira::shared::StaticBody2DComponent newVal = oldVal;
    newVal.friction = static_cast<float>(m_sbFriction->value());
    newVal.restitution = static_cast<float>(m_sbRestitution->value());
    newVal.constantLinearVelocity.x = static_cast<float>(m_sbConstLinX->value());
    newVal.constantLinearVelocity.y = static_cast<float>(m_sbConstLinY->value());
    newVal.constantAngularVelocity = static_cast<float>(m_sbConstAng->value());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::StaticBody2DComponent>(m_scene,
                                                                                        m_entityId,
                                                                                        oldVal,
                                                                                        newVal,
                                                                                        i18n("Edit Static Body 2D"),
                                                                                        [this](kaira::shared::EntityId targetId) {
                                                                                            refreshEntity(targetId);
                                                                                        }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onAnimatableBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::AnimatableBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::AnimatableBody2DComponent oldVal = *existing;
    kaira::shared::AnimatableBody2DComponent newVal = oldVal;
    newVal.friction = static_cast<float>(m_abFriction->value());
    newVal.restitution = static_cast<float>(m_abRestitution->value());
    newVal.syncToPhysics = m_abSyncToPhysics->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::AnimatableBody2DComponent>(m_scene,
                                                                                            m_entityId,
                                                                                            oldVal,
                                                                                            newVal,
                                                                                            i18n("Edit Animatable Body 2D"),
                                                                                            [this](kaira::shared::EntityId targetId) {
                                                                                                refreshEntity(targetId);
                                                                                            }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onRigidBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::RigidBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::RigidBody2DComponent oldVal = *existing;
    kaira::shared::RigidBody2DComponent newVal = oldVal;
    newVal.gravityScale = static_cast<float>(m_rbGravityScale->value());
    newVal.mass = static_cast<float>(m_rbMass->value());
    newVal.linearDamping = static_cast<float>(m_rbLinearDamping->value());
    newVal.angularDamping = static_cast<float>(m_rbAngularDamping->value());
    newVal.friction = static_cast<float>(m_rbFriction->value());
    newVal.restitution = static_cast<float>(m_rbRestitution->value());
    newVal.inertia = static_cast<float>(m_rbInertia->value());
    newVal.fixedRotation = m_rbFixedRotation->isChecked();
    newVal.canSleep = m_rbCanSleep->isChecked();
    newVal.continuousCollision = m_rbContinuousCollision->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::RigidBody2DComponent>(m_scene,
                                                                                       m_entityId,
                                                                                       oldVal,
                                                                                       newVal,
                                                                                       i18n("Edit Rigid Body 2D"),
                                                                                       [this](kaira::shared::EntityId targetId) {
                                                                                           refreshEntity(targetId);
                                                                                       }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onColliderEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::Collider2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::Collider2DComponent oldVal = *existing;
    kaira::shared::Collider2DComponent newVal;
    newVal.shape = static_cast<kaira::shared::Collider2DShape>(m_colShape->currentData().toInt());
    newVal.offset = {
        static_cast<float>(m_colOffsetX->value()),
        static_cast<float>(m_colOffsetY->value()),
    };
    newVal.size = {
        static_cast<float>(m_colSizeX->value()),
        static_cast<float>(m_colSizeY->value()),
    };
    newVal.radius = static_cast<float>(m_colRadius->value());
    newVal.isTrigger = m_colIsTrigger->isChecked();
    newVal.hasDebugColor = m_colUseDebugColor->isChecked();
    const QColor dbgColor = m_colDebugColor->color();
    newVal.debugColor = {
        static_cast<float>(dbgColor.redF()),
        static_cast<float>(dbgColor.greenF()),
        static_cast<float>(dbgColor.blueF()),
        static_cast<float>(dbgColor.alphaF()),
    };

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::Collider2DComponent>(m_scene,
                                                                                      m_entityId,
                                                                                      oldVal,
                                                                                      newVal,
                                                                                      i18n("Edit Collider 2D"),
                                                                                      [this](kaira::shared::EntityId targetId) {
                                                                                          refreshEntity(targetId);
                                                                                      }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}
