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

void InspectorWidget::onSceneLightingEdited()
{
    if (m_updating || m_scene == nullptr) {
        return;
    }
    const SceneLightingState oldState{m_scene->lightingEnabled, m_scene->ambientColor, m_scene->ambientIntensity, m_scene->lightingQuality};
    const QColor c = m_sceneAmbientColor->color();
    SceneLightingState newState;
    newState.enabled = m_sceneLightingEnabled->isChecked();
    newState.ambientColor = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1.0f};
    newState.ambientIntensity = static_cast<float>(m_sceneAmbientIntensity->value());
    newState.quality = static_cast<kaira::shared::LightingQuality>(m_sceneLightingQuality->currentData().toInt());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetSceneLightingCommand(m_scene, oldState, newState, i18n("Edit 2D Lighting"), [this]() {
            if (m_mode == Mode::Scene) {
                setSceneSelected();
            } else if (m_mode == Mode::Entity && m_entityId != kaira::shared::kInvalidEntityId) {
                refreshEntity(m_entityId);
            }
            Q_EMIT sceneModified();
        }));
    } else {
        m_scene->lightingEnabled = newState.enabled;
        m_scene->ambientColor = newState.ambientColor;
        m_scene->ambientIntensity = newState.ambientIntensity;
        m_scene->lightingQuality = newState.quality;
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onApplySceneLightingPreset(int presetId)
{
    if (m_scene == nullptr) {
        return;
    }
    const SceneLightingState oldState{m_scene->lightingEnabled, m_scene->ambientColor, m_scene->ambientIntensity, m_scene->lightingQuality};
    SceneLightingState newState = oldState;
    newState.enabled = true;
    switch (presetId) {
    case 0: // daylight
        newState.ambientColor = {0.95f, 0.96f, 1.0f, 1.0f};
        newState.ambientIntensity = 1.0f;
        break;
    case 1: // overcast
        newState.ambientColor = {0.65f, 0.68f, 0.75f, 1.0f};
        newState.ambientIntensity = 0.9f;
        break;
    case 2: // sunset / dusk
        newState.ambientColor = {0.75f, 0.45f, 0.35f, 1.0f};
        newState.ambientIntensity = 0.65f;
        break;
    case 3: // night
        newState.ambientColor = {0.10f, 0.13f, 0.25f, 1.0f};
        newState.ambientIntensity = 1.0f;
        break;
    case 4: // cave / dungeon
        newState.ambientColor = {0.06f, 0.06f, 0.09f, 1.0f};
        newState.ambientIntensity = 1.0f;
        break;
    case 5: // neon / cyberpunk
        newState.ambientColor = {0.12f, 0.06f, 0.22f, 1.0f};
        newState.ambientIntensity = 0.9f;
        break;
    default:
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetSceneLightingCommand(m_scene, oldState, newState, i18n("Apply Lighting Mood"), [this]() {
            if (m_mode == Mode::Scene) {
                setSceneSelected();
            } else if (m_mode == Mode::Entity && m_entityId != kaira::shared::kInvalidEntityId) {
                refreshEntity(m_entityId);
            }
            Q_EMIT sceneModified();
        }));
    } else {
        m_scene->lightingEnabled = newState.enabled;
        m_scene->ambientColor = newState.ambientColor;
        m_scene->ambientIntensity = newState.ambientIntensity;
        setSceneSelected();
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onEnableSceneLighting()
{
    if (m_scene == nullptr || m_scene->lightingEnabled) {
        return;
    }
    const SceneLightingState oldState{m_scene->lightingEnabled, m_scene->ambientColor, m_scene->ambientIntensity, m_scene->lightingQuality};
    SceneLightingState newState = oldState;
    newState.enabled = true;
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetSceneLightingCommand(m_scene, oldState, newState, i18n("Enable Scene Lighting"), [this]() {
            if (m_mode == Mode::Entity && m_entityId != kaira::shared::kInvalidEntityId) {
                refreshEntity(m_entityId);
            } else if (m_mode == Mode::Scene) {
                setSceneSelected();
            }
            Q_EMIT sceneModified();
        }));
    } else {
        m_scene->lightingEnabled = true;
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onPointLightEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::PointLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::PointLight2DComponent oldVal = *existing;
    kaira::shared::PointLight2DComponent newVal = oldVal;
    const QColor c = m_pointLightColor->color();
    newVal.enabled = m_pointLightEnabled->isChecked();
    newVal.castShadows = m_pointLightCastShadows->isChecked();
    newVal.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1.0f};
    newVal.intensity = static_cast<float>(m_pointLightIntensity->value());
    newVal.radius = static_cast<float>(m_pointLightRadius->value());
    newVal.falloff = static_cast<float>(m_pointLightFalloff->value());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::PointLight2DComponent>(m_scene,
                                                                                        m_entityId,
                                                                                        oldVal,
                                                                                        newVal,
                                                                                        i18n("Edit Point Light 2D"),
                                                                                        [this](kaira::shared::EntityId targetId) {
                                                                                            refreshEntity(targetId);
                                                                                        }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onApplyPointLightPreset(int presetId)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::PointLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::PointLight2DComponent oldVal = *existing;
    kaira::shared::PointLight2DComponent newVal;
    newVal.enabled = true;
    switch (presetId) {
    case 0: // torch / campfire
        newVal.color = {1.0f, 0.55f, 0.20f, 1.0f};
        newVal.intensity = 1.8f;
        newVal.radius = 5.5f;
        newVal.falloff = 1.6f;
        newVal.castShadows = true;
        break;
    case 1: // lantern / lamp
        newVal.color = {1.0f, 0.85f, 0.55f, 1.0f};
        newVal.intensity = 1.5f;
        newVal.radius = 7.5f;
        newVal.falloff = 1.2f;
        newVal.castShadows = true;
        break;
    case 2: // flashlight
        newVal.color = {0.92f, 0.96f, 1.0f, 1.0f};
        newVal.intensity = 2.2f;
        newVal.radius = 9.0f;
        newVal.falloff = 2.2f;
        newVal.castShadows = true;
        break;
    case 3: // neon cyan glow
        newVal.color = {0.15f, 0.95f, 1.0f, 1.0f};
        newVal.intensity = 1.6f;
        newVal.radius = 4.5f;
        newVal.falloff = 1.4f;
        newVal.castShadows = false;
        break;
    case 4: // magic / portal
        newVal.color = {0.75f, 0.30f, 1.0f, 1.0f};
        newVal.intensity = 1.9f;
        newVal.radius = 5.0f;
        newVal.falloff = 1.3f;
        newVal.castShadows = false;
        break;
    case 5: // item pickup
        newVal.color = {1.0f, 0.92f, 0.45f, 1.0f};
        newVal.intensity = 1.2f;
        newVal.radius = 2.5f;
        newVal.falloff = 1.8f;
        newVal.castShadows = false;
        break;
    default:
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::PointLight2DComponent>(m_scene,
                                                                                        m_entityId,
                                                                                        oldVal,
                                                                                        newVal,
                                                                                        i18n("Apply Point Light Preset"),
                                                                                        [this](kaira::shared::EntityId targetId) {
                                                                                            refreshEntity(targetId);
                                                                                        }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onDirectionalLightEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::DirectionalLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::DirectionalLight2DComponent oldVal = *existing;
    kaira::shared::DirectionalLight2DComponent newVal = oldVal;
    const QColor c = m_dirLightColor->color();
    newVal.enabled = m_dirLightEnabled->isChecked();
    newVal.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1.0f};
    newVal.intensity = static_cast<float>(m_dirLightIntensity->value());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::DirectionalLight2DComponent>(m_scene,
                                                                                              m_entityId,
                                                                                              oldVal,
                                                                                              newVal,
                                                                                              i18n("Edit Directional Light 2D"),
                                                                                              [this](kaira::shared::EntityId targetId) {
                                                                                                  refreshEntity(targetId);
                                                                                              }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onApplyDirectionalLightPreset(int presetId)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::DirectionalLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::DirectionalLight2DComponent oldVal = *existing;
    kaira::shared::DirectionalLight2DComponent newVal;
    newVal.enabled = true;
    switch (presetId) {
    case 0: // sunlight
        newVal.color = {1.0f, 0.96f, 0.88f, 1.0f};
        newVal.intensity = 1.0f;
        break;
    case 1: // moonlight
        newVal.color = {0.45f, 0.58f, 0.95f, 1.0f};
        newVal.intensity = 0.35f;
        break;
    case 2: // sunset
        newVal.color = {1.0f, 0.55f, 0.30f, 1.0f};
        newVal.intensity = 0.7f;
        break;
    case 3: // overcast
        newVal.color = {0.72f, 0.76f, 0.82f, 1.0f};
        newVal.intensity = 0.5f;
        break;
    default:
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::DirectionalLight2DComponent>(m_scene,
                                                                                              m_entityId,
                                                                                              oldVal,
                                                                                              newVal,
                                                                                              i18n("Apply Directional Light Preset"),
                                                                                              [this](kaira::shared::EntityId targetId) {
                                                                                                  refreshEntity(targetId);
                                                                                              }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::applyLightOccluderValue(const kaira::shared::LightOccluder2DComponent &oldVal,
                                              const kaira::shared::LightOccluder2DComponent &newVal,
                                              const QString &undoLabel)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::LightOccluder2DComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           oldVal,
                                                                                           newVal,
                                                                                           undoLabel,
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                           }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onLightOccluderEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::LightOccluder2DComponent oldVal = *existing;
    kaira::shared::LightOccluder2DComponent newVal = oldVal;
    newVal.enabled = m_occluderEnabled->isChecked();
    newVal.shape = static_cast<kaira::shared::LightOccluder2DShape>(m_occluderShape->currentData().toInt());
    newVal.offset = {static_cast<float>(m_occluderOffsetX->value()), static_cast<float>(m_occluderOffsetY->value())};
    newVal.size = {static_cast<float>(m_occluderSizeX->value()), static_cast<float>(m_occluderSizeY->value())};
    newVal.radius = static_cast<float>(m_occluderRadius->value());
    newVal.closed = m_occluderClosed->isChecked();
    if (newVal.shape == kaira::shared::LightOccluder2DShape::Polygon && newVal.polygon.empty()) {
        newVal.polygon = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    }
    applyLightOccluderValue(oldVal, newVal, i18n("Edit Light Occluder 2D"));
}

void InspectorWidget::onMatchOccluderToCollider()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    const auto *collider = entity->getComponent<kaira::shared::Collider2DComponent>();
    if (!existing || !collider) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    newVal.offset = collider->offset;
    if (collider->shape == kaira::shared::Collider2DShape::Circle) {
        newVal.shape = kaira::shared::LightOccluder2DShape::Circle;
        newVal.radius = collider->radius;
    } else {
        newVal.shape = kaira::shared::LightOccluder2DShape::Box;
        newVal.size = collider->size;
    }
    applyLightOccluderValue(*existing, newVal, i18n("Match Occluder to Collider"));
}

void InspectorWidget::onMatchOccluderToSprite()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    const auto *sprite = entity->getComponent<kaira::shared::SpriteComponent>();
    if (!existing || !sprite) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    newVal.shape = kaira::shared::LightOccluder2DShape::Box;
    newVal.size = sprite->size;
    applyLightOccluderValue(*existing, newVal, i18n("Match Occluder to Sprite"));
}

void InspectorWidget::onAddOccluderVertex()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    const kaira::shared::Vec2 nextVert = newVal.polygon.empty() ? kaira::shared::Vec2{0.0f, 0.0f} : (newVal.polygon.back() + kaira::shared::Vec2{0.5f, 0.0f});
    newVal.polygon.push_back(nextVert);
    applyLightOccluderValue(*existing, newVal, i18n("Add Occluder Vertex"));
}

void InspectorWidget::onResetOccluderSquare()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    newVal.polygon = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    newVal.closed = true;
    applyLightOccluderValue(*existing, newVal, i18n("Reset Occluder Polygon"));
}

void InspectorWidget::onReverseOccluderWinding()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing || existing->polygon.size() < 2) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    std::reverse(newVal.polygon.begin(), newVal.polygon.end());
    applyLightOccluderValue(*existing, newVal, i18n("Reverse Occluder Winding"));
}

void InspectorWidget::onCreateOccluderFromCollider()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity || entity->hasComponent<kaira::shared::LightOccluder2DComponent>()) {
        return;
    }
    const auto *collider = entity->getComponent<kaira::shared::Collider2DComponent>();
    if (!collider) {
        return;
    }
    kaira::shared::LightOccluder2DComponent occluder;
    occluder.enabled = true;
    occluder.offset = collider->offset;
    if (collider->shape == kaira::shared::Collider2DShape::Circle) {
        occluder.shape = kaira::shared::LightOccluder2DShape::Circle;
        occluder.radius = collider->radius;
    } else {
        occluder.shape = kaira::shared::LightOccluder2DShape::Box;
        occluder.size = collider->size;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::LightOccluder2DComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           std::nullopt,
                                                                                           occluder,
                                                                                           i18n("Create Occluder from Collider"),
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                           }));
    } else {
        entity->setComponent(occluder);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::rebuildOccluderVerticesList(const kaira::shared::LightOccluder2DComponent &occluder)
{
    if (m_occluderVerticesLayout == nullptr) {
        return;
    }
    while (QLayoutItem *item = m_occluderVerticesLayout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }

    for (std::size_t i = 0; i < occluder.polygon.size(); ++i) {
        auto *row = new QWidget(m_occluderPolygonContainer);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(4);
        auto *idxLabel = new QLabel(QString::number(i), row);
        idxLabel->setMinimumWidth(18);
        auto *xSpin = createSpinBox(occluder.polygon[i].x, 0.1);
        xSpin->setRange(-10000.0, 10000.0);
        makeCompactSpinBox(xSpin);
        auto *ySpin = createSpinBox(occluder.polygon[i].y, 0.1);
        ySpin->setRange(-10000.0, 10000.0);
        makeCompactSpinBox(ySpin);
        auto *removeBtn = new QToolButton(row);
        removeBtn->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
        removeBtn->setAutoRaise(true);
        removeBtn->setToolTip(i18n("Remove vertex"));
        rowLayout->addWidget(idxLabel);
        rowLayout->addWidget(xSpin);
        rowLayout->addWidget(ySpin);
        rowLayout->addWidget(removeBtn);

        auto commitVert = [this, i, xSpin, ySpin]() {
            if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
                return;
            }
            auto *entity = m_scene->findEntity(m_entityId);
            const auto *existing = entity ? entity->getComponent<kaira::shared::LightOccluder2DComponent>() : nullptr;
            if (!existing || i >= existing->polygon.size()) {
                return;
            }
            kaira::shared::LightOccluder2DComponent newVal = *existing;
            newVal.polygon[i] = {static_cast<float>(xSpin->value()), static_cast<float>(ySpin->value())};
            applyLightOccluderValue(*existing, newVal, i18n("Move Occluder Vertex"));
        };
        connect(xSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, commitVert);
        connect(ySpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, commitVert);
        connect(removeBtn, &QToolButton::clicked, this, [this, i]() {
            if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
                return;
            }
            auto *entity = m_scene->findEntity(m_entityId);
            const auto *existing = entity ? entity->getComponent<kaira::shared::LightOccluder2DComponent>() : nullptr;
            if (!existing || i >= existing->polygon.size()) {
                return;
            }
            kaira::shared::LightOccluder2DComponent newVal = *existing;
            newVal.polygon.erase(newVal.polygon.begin() + static_cast<std::ptrdiff_t>(i));
            applyLightOccluderValue(*existing, newVal, i18n("Remove Occluder Vertex"));
        });

        m_occluderVerticesLayout->addWidget(row);
    }
}
