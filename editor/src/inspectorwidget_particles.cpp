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

namespace
{

kaira::shared::ParticleEmitter2DComponent makeParticlePreset(int presetId, const kaira::shared::ParticleEmitter2DComponent &current)
{
    kaira::shared::ParticleEmitter2DComponent p;
    p.layer = current.layer;
    p.texturePath = current.texturePath;

    switch (presetId) {
    case 0: // Fire
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = true;
        p.maxParticles = 180;
        p.emissionRate = 60.0f;
        p.burstCount = 0;
        p.lifetimeMin = 0.35f;
        p.lifetimeMax = 0.8f;
        p.spawnArea = {0.6f, 0.1f};
        p.directionAngle = 90.0f;
        p.spreadAngle = 28.0f;
        p.speedMin = 1.5f;
        p.speedMax = 3.2f;
        p.gravity = {0.0f, 1.8f};
        p.damping = 0.4f;
        p.rotationMin = -25.0f;
        p.rotationMax = 25.0f;
        p.angularVelocityMin = -45.0f;
        p.angularVelocityMax = 45.0f;
        p.sizeStart = 0.45f;
        p.sizeEnd = 0.05f;
        p.colorStart = {1.0f, 0.65f, 0.15f, 0.95f};
        p.colorEnd = {0.9f, 0.1f, 0.02f, 0.0f};
        break;
    case 1: // Smoke
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = false;
        p.maxParticles = 120;
        p.emissionRate = 18.0f;
        p.burstCount = 0;
        p.lifetimeMin = 1.2f;
        p.lifetimeMax = 2.4f;
        p.spawnArea = {0.5f, 0.2f};
        p.directionAngle = 90.0f;
        p.spreadAngle = 36.0f;
        p.speedMin = 0.5f;
        p.speedMax = 1.2f;
        p.gravity = {0.2f, 0.5f};
        p.damping = 0.2f;
        p.rotationMin = -180.0f;
        p.rotationMax = 180.0f;
        p.angularVelocityMin = -30.0f;
        p.angularVelocityMax = 30.0f;
        p.sizeStart = 0.35f;
        p.sizeEnd = 1.1f;
        p.colorStart = {0.55f, 0.55f, 0.58f, 0.55f};
        p.colorEnd = {0.3f, 0.3f, 0.34f, 0.0f};
        break;
    case 2: // Sparks
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = true;
        p.maxParticles = 200;
        p.emissionRate = 45.0f;
        p.burstCount = 24;
        p.lifetimeMin = 0.25f;
        p.lifetimeMax = 0.7f;
        p.spawnArea = {0.0f, 0.0f};
        p.directionAngle = 90.0f;
        p.spreadAngle = 140.0f;
        p.speedMin = 3.0f;
        p.speedMax = 7.5f;
        p.gravity = {0.0f, -11.0f};
        p.damping = 0.5f;
        p.rotationMin = 0.0f;
        p.rotationMax = 360.0f;
        p.angularVelocityMin = -180.0f;
        p.angularVelocityMax = 180.0f;
        p.sizeStart = 0.14f;
        p.sizeEnd = 0.02f;
        p.colorStart = {1.0f, 0.92f, 0.5f, 1.0f};
        p.colorEnd = {1.0f, 0.3f, 0.05f, 0.0f};
        break;
    case 3: // Rain
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = false;
        p.maxParticles = 400;
        p.emissionRate = 120.0f;
        p.burstCount = 0;
        p.lifetimeMin = 1.0f;
        p.lifetimeMax = 1.6f;
        p.spawnArea = {14.0f, 0.2f};
        p.directionAngle = -80.0f;
        p.spreadAngle = 6.0f;
        p.speedMin = 8.0f;
        p.speedMax = 11.0f;
        p.gravity = {0.0f, -4.0f};
        p.damping = 0.0f;
        p.sizeStart = 0.09f;
        p.sizeEnd = 0.09f;
        p.colorStart = {0.55f, 0.78f, 1.0f, 0.75f};
        p.colorEnd = {0.55f, 0.78f, 1.0f, 0.1f};
        break;
    case 4: // Snow
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = false;
        p.maxParticles = 300;
        p.emissionRate = 40.0f;
        p.burstCount = 0;
        p.lifetimeMin = 3.0f;
        p.lifetimeMax = 5.0f;
        p.spawnArea = {14.0f, 0.4f};
        p.directionAngle = -90.0f;
        p.spreadAngle = 35.0f;
        p.speedMin = 0.6f;
        p.speedMax = 1.4f;
        p.gravity = {0.15f, -0.35f};
        p.damping = 0.15f;
        p.rotationMin = 0.0f;
        p.rotationMax = 360.0f;
        p.angularVelocityMin = -40.0f;
        p.angularVelocityMax = 40.0f;
        p.sizeStart = 0.16f;
        p.sizeEnd = 0.12f;
        p.colorStart = {0.95f, 0.97f, 1.0f, 0.9f};
        p.colorEnd = {0.95f, 0.97f, 1.0f, 0.0f};
        break;
    case 5: // Explosion
        p.emitting = true;
        p.oneShot = true;
        p.localSpace = false;
        p.additive = true;
        p.maxParticles = 256;
        p.emissionRate = 0.0f;
        p.burstCount = 64;
        p.lifetimeMin = 0.35f;
        p.lifetimeMax = 0.95f;
        p.spawnArea = {0.2f, 0.2f};
        p.directionAngle = 0.0f;
        p.spreadAngle = 360.0f;
        p.speedMin = 2.0f;
        p.speedMax = 8.0f;
        p.gravity = {0.0f, -6.0f};
        p.damping = 1.6f;
        p.rotationMin = 0.0f;
        p.rotationMax = 360.0f;
        p.angularVelocityMin = -240.0f;
        p.angularVelocityMax = 240.0f;
        p.sizeStart = 0.45f;
        p.sizeEnd = 0.02f;
        p.colorStart = {1.0f, 0.85f, 0.3f, 1.0f};
        p.colorEnd = {0.85f, 0.12f, 0.05f, 0.0f};
        break;
    default:
        break;
    }
    return p;
}

} // namespace

void InspectorWidget::onParticleEmitterEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::ParticleEmitter2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::ParticleEmitter2DComponent oldVal = *existing;
    kaira::shared::ParticleEmitter2DComponent newVal;
    newVal.emitting = m_particleEmitting->isChecked();
    newVal.oneShot = m_particleOneShot->isChecked();
    newVal.localSpace = m_particleLocalSpace->isChecked();
    newVal.additive = m_particleAdditive->isChecked();
    newVal.maxParticles = m_particleMaxParticles->value();
    newVal.emissionRate = static_cast<float>(m_particleEmissionRate->value());
    newVal.burstCount = m_particleBurstCount->value();
    newVal.lifetimeMin = static_cast<float>(m_particleLifetimeMin->value());
    newVal.lifetimeMax = static_cast<float>(m_particleLifetimeMax->value());
    newVal.spawnOffset = {static_cast<float>(m_particleOffsetX->value()), static_cast<float>(m_particleOffsetY->value())};
    newVal.spawnArea = {static_cast<float>(m_particleAreaX->value()), static_cast<float>(m_particleAreaY->value())};
    newVal.directionAngle = static_cast<float>(m_particleDirection->value());
    newVal.spreadAngle = static_cast<float>(m_particleSpread->value());
    newVal.speedMin = static_cast<float>(m_particleSpeedMin->value());
    newVal.speedMax = static_cast<float>(m_particleSpeedMax->value());
    newVal.gravity = {static_cast<float>(m_particleGravityX->value()), static_cast<float>(m_particleGravityY->value())};
    newVal.damping = static_cast<float>(m_particleDamping->value());
    newVal.rotationMin = static_cast<float>(m_particleRotationMin->value());
    newVal.rotationMax = static_cast<float>(m_particleRotationMax->value());
    newVal.angularVelocityMin = static_cast<float>(m_particleAngVelMin->value());
    newVal.angularVelocityMax = static_cast<float>(m_particleAngVelMax->value());
    newVal.sizeStart = static_cast<float>(m_particleSizeStart->value());
    newVal.sizeEnd = static_cast<float>(m_particleSizeEnd->value());

    const QColor cStart = m_particleColorStart->color();
    const QColor cEnd = m_particleColorEnd->color();
    newVal.colorStart = {
        static_cast<float>(cStart.redF()),
        static_cast<float>(cStart.greenF()),
        static_cast<float>(cStart.blueF()),
        static_cast<float>(cStart.alphaF()),
    };
    newVal.colorEnd = {
        static_cast<float>(cEnd.redF()),
        static_cast<float>(cEnd.greenF()),
        static_cast<float>(cEnd.blueF()),
        static_cast<float>(cEnd.alphaF()),
    };
    newVal.layer = m_particleLayer->value();
    newVal.texturePath = m_particleTextureEdit->text().trimmed().toStdString();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::ParticleEmitter2DComponent>(m_scene,
                                                                                             m_entityId,
                                                                                             oldVal,
                                                                                             newVal,
                                                                                             i18n("Edit Particle Emitter 2D"),
                                                                                             [this](kaira::shared::EntityId id) {
                                                                                                 refreshEntity(id);
                                                                                                 Q_EMIT sceneModified();
                                                                                             }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onBrowseParticleTexture()
{
    if (m_scene == nullptr || m_mode != Mode::Entity) {
        return;
    }
    const QString startDir = m_projectRoot.isEmpty() ? QDir::homePath() : m_projectRoot;
    const QString chosen = QFileDialog::getOpenFileName(this, i18n("Select Particle Texture"), startDir, i18n("Images (*.png *.jpg *.jpeg *.bmp *.webp)"));
    if (chosen.isEmpty()) {
        return;
    }

    QString relativePath = chosen;
    if (!m_projectRoot.isEmpty()) {
        const QString rel = QDir(m_projectRoot).relativeFilePath(chosen);
        if (rel.startsWith(QStringLiteral("..")) || QDir::isAbsolutePath(rel)) {
            KMessageBox::error(this, i18n("Texture files must be located inside the current project folder."), i18n("Select Particle Texture"));
            return;
        }
        relativePath = QDir::cleanPath(rel);
    }
    m_particleTextureEdit->setText(relativePath);
    onParticleEmitterEdited();
}

void InspectorWidget::onClearParticleTexture()
{
    m_particleTextureEdit->clear();
    onParticleEmitterEdited();
}

void InspectorWidget::onApplyParticlePreset(int presetId)
{
    if (m_scene == nullptr || m_mode != Mode::Entity) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::ParticleEmitter2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::ParticleEmitter2DComponent oldVal = *existing;
    const kaira::shared::ParticleEmitter2DComponent newVal = makeParticlePreset(presetId, oldVal);
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::ParticleEmitter2DComponent>(m_scene,
                                                                                             m_entityId,
                                                                                             oldVal,
                                                                                             newVal,
                                                                                             i18n("Apply Particle Preset"),
                                                                                             [this](kaira::shared::EntityId id) {
                                                                                                 refreshEntity(id);
                                                                                                 Q_EMIT sceneModified();
                                                                                             }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
    if (m_particlePreviewActive) {
        Q_EMIT particlePreviewRestartRequested(m_entityId);
    }
}

void InspectorWidget::onParticlePreviewToggled(bool active)
{
    if (m_entityId == kaira::shared::kInvalidEntityId) {
        stopParticlePreview();
        return;
    }
    m_particlePreviewActive = active;
    m_particlePreviewToggle->setIcon(QIcon::fromTheme(active ? QStringLiteral("media-playback-pause") : QStringLiteral("media-playback-start")));
    m_particlePreviewToggle->setText(active ? i18n("Previewing") : i18n("Preview"));
    Q_EMIT particlePreviewChanged(m_entityId, active);
}

void InspectorWidget::onParticlePreviewRestart()
{
    if (m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (!m_particlePreviewActive) {
        QSignalBlocker blocker(m_particlePreviewToggle);
        m_particlePreviewActive = true;
        m_particlePreviewToggle->setChecked(true);
        m_particlePreviewToggle->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
        m_particlePreviewToggle->setText(i18n("Previewing"));
    }
    Q_EMIT particlePreviewRestartRequested(m_entityId);
}

void InspectorWidget::onParticlePreviewBurst()
{
    if (m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (!m_particlePreviewActive) {
        QSignalBlocker blocker(m_particlePreviewToggle);
        m_particlePreviewActive = true;
        m_particlePreviewToggle->setChecked(true);
        m_particlePreviewToggle->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
        m_particlePreviewToggle->setText(i18n("Previewing"));
    }
    Q_EMIT particlePreviewBurstRequested(m_entityId);
}

void InspectorWidget::onParticlePreviewClear()
{
    stopParticlePreview();
}

void InspectorWidget::stopParticlePreview()
{
    const bool wasActive = m_particlePreviewActive;
    m_particlePreviewActive = false;
    if (m_particlePreviewToggle != nullptr) {
        QSignalBlocker blocker(m_particlePreviewToggle);
        m_particlePreviewToggle->setChecked(false);
        m_particlePreviewToggle->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
        m_particlePreviewToggle->setText(i18n("Preview"));
    }
    if (wasActive) {
        Q_EMIT particlePreviewCleared();
    }
}
