// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "viewportwindow.h"
#include "kairaeditorsettings.h"
#include "nativewindowhandle.h"
#include "selectionutils.h"
#include "undocommands.h"

#include <kaira/runtime/particle_system.hpp>
#include <kaira/runtime/property_animation.hpp>
#include <kaira/shared/scene_resolver.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KDirWatch>
#include <KLocalizedString>

#include <QDir>
#include <QEvent>
#include <QExposeEvent>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QResizeEvent>
#include <QUndoStack>
#include <QWheelEvent>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

namespace
{

constexpr float kMinViewportZoom = 0.05f;
constexpr float kMaxViewportZoom = 100.0f;
constexpr float kDefaultViewportZoom = 50.0f;
constexpr double kMarqueeDragThresholdPx = 4.0;

} // namespace

ViewportWindow::ViewportWindow(QWindow *parent)
    : QWindow(parent)
{
    setSurfaceType(QSurface::VulkanSurface);
}

ViewportWindow::~ViewportWindow()
{
    m_engine.shutdown();
}

void ViewportWindow::instantiateCurrentScene()
{
    if (m_scene == nullptr) {
        m_engine.runtimeScene().clear();
        return;
    }

    if (!m_projectRoot.isEmpty()) {
        const auto loader = [this](const std::string &scenePath, kaira::shared::Scene &outScene) {
            const QString qPath = QString::fromStdString(scenePath);
            const QString fullPath = QFileInfo(qPath).isAbsolute() ? qPath : QDir(m_projectRoot).filePath(qPath);
            return kaira::shared::loadScene(fullPath.toStdString(), outScene);
        };
        const auto resolveResult = kaira::shared::resolveScene(*m_scene, loader);
        if (resolveResult.ok) {
            m_engine.instantiateScene(resolveResult.resolved.scene);
            m_engine.runtimeScene().setLightingEnabled(m_scene->lightingEnabled && m_lightingPreviewEnabled);
            return;
        }
    }

    m_engine.instantiateScene(*m_scene);
    m_engine.runtimeScene().setLightingEnabled(m_scene->lightingEnabled && m_lightingPreviewEnabled);
}

void ViewportWindow::setLightingPreviewEnabled(bool enabled)
{
    if (m_lightingPreviewEnabled == enabled) {
        return;
    }
    m_lightingPreviewEnabled = enabled;
    if (m_scene != nullptr) {
        m_engine.runtimeScene().setLightingEnabled(m_scene->lightingEnabled && m_lightingPreviewEnabled);
    }
    renderNow();
}

void ViewportWindow::setScene(kaira::shared::Scene *scene)
{
    if (m_isDraggingGizmo) {
        cancelGizmoDrag();
    }
    cancelMarquee();
    m_scene = scene;
    m_selectedEntityIds.clear();
    m_animPreview = {};
    m_hoveredHandle = GizmoHandle::None;
    instantiateCurrentScene();
}

void ViewportWindow::setUndoStack(QUndoStack *undoStack)
{
    m_undoStack = undoStack;
}

ViewportTool ViewportWindow::activeTool() const
{
    return m_activeTool;
}

void ViewportWindow::setSelectedEntity(kaira::shared::EntityId id)
{
    if (id == kaira::shared::kInvalidEntityId) {
        setSelectedEntities({});
        return;
    }
    setSelectedEntities({id});
}

void ViewportWindow::setSelectedEntities(const std::vector<kaira::shared::EntityId> &ids)
{
    const auto normalized = SelectionUtils::normalizeSelection(ids);
    if (m_selectedEntityIds == normalized) {
        return;
    }
    if (m_isDraggingGizmo) {
        cancelGizmoDrag();
    }
    m_selectedEntityIds = normalized;
    m_hoveredHandle = GizmoHandle::None;
    updateHoverCursor();
}

void ViewportWindow::setActiveTool(ViewportTool tool)
{
    if (m_activeTool == tool) {
        return;
    }
    if (m_isDraggingGizmo) {
        cancelGizmoDrag();
    }
    m_activeTool = tool;
    m_hoveredHandle = GizmoHandle::None;
    updateHoverCursor();
}

void ViewportWindow::setProjectRoot(const QString &path)
{
    if (m_mapWatch == nullptr) {
        m_mapWatch = new KDirWatch(this);
        connect(m_mapWatch, &KDirWatch::dirty, this, &ViewportWindow::onWatchedFileChanged);
        connect(m_mapWatch, &KDirWatch::created, this, &ViewportWindow::onWatchedFileChanged);
    }
    if (!m_projectRoot.isEmpty()) {
        m_mapWatch->removeDir(m_projectRoot);
    }

    m_projectRoot = path;
    m_engine.resources().setProjectRoot(path.toStdString());

    if (!m_projectRoot.isEmpty()) {
        m_mapWatch->addDir(m_projectRoot, KDirWatch::WatchSubDirs);
    }
    if (isExposed() && m_engine.isInitialized()) {
        renderNow();
    }
}

void ViewportWindow::setDefaultTextureFilter(kaira::shared::TextureFilter filter)
{
    m_engine.resources().setDefaultTextureFilter(filter);
    if (isExposed() && m_engine.isInitialized()) {
        renderNow();
    }
}

void ViewportWindow::setGravity(kaira::shared::Vec2 gravity)
{
    m_gravity = gravity;
    if (m_engine.isInitialized()) {
        m_engine.physics().setGravity(gravity);
    }
}

void ViewportWindow::onWatchedFileChanged(const QString &path)
{
    if (!m_engine.isInitialized()) {
        return;
    }

    const QString lower = path.toLower();
    bool reloaded = false;

    if (lower.endsWith(QStringLiteral(".tmx"))) {
        reloaded = m_engine.resources().reloadTilemap(path.toStdString());
    } else if (lower.endsWith(QStringLiteral(".tsx"))) {
        reloaded = m_engine.resources().reloadAllTilemaps();
    } else if (lower.endsWith(QStringLiteral(".spv"))) {
        reloaded = m_engine.resources().reloadShader(path.toStdString());
    }

    if (reloaded && isExposed()) {
        renderNow();
    }
}

void ViewportWindow::reloadShader(const QString &spvPath)
{
    if (!m_engine.isInitialized()) {
        return;
    }
    if (m_engine.resources().reloadShader(spvPath.toStdString()) && isExposed()) {
        renderNow();
    }
}

namespace
{

void syncAuthoredToParticlePreview(const kaira::shared::ParticleEmitter2DComponent &authored, kaira::runtime::ParticleEmitter2DComponent &sim)
{
    // preserve live emitting state for one-shot emitters that already fired their burst
    if (!authored.oneShot) {
        sim.emitting = authored.emitting;
    }
    sim.oneShot = authored.oneShot;
    sim.localSpace = authored.localSpace;
    sim.maxParticles = authored.maxParticles;
    sim.emissionRate = authored.emissionRate;
    sim.burstCount = authored.burstCount;
    sim.lifetimeMin = authored.lifetimeMin;
    sim.lifetimeMax = authored.lifetimeMax;
    sim.spawnOffset = authored.spawnOffset;
    sim.spawnArea = authored.spawnArea;
    sim.directionAngle = authored.directionAngle;
    sim.spreadAngle = authored.spreadAngle;
    sim.speedMin = authored.speedMin;
    sim.speedMax = authored.speedMax;
    sim.gravity = authored.gravity;
    sim.damping = authored.damping;
    sim.rotationMin = authored.rotationMin;
    sim.rotationMax = authored.rotationMax;
    sim.angularVelocityMin = authored.angularVelocityMin;
    sim.angularVelocityMax = authored.angularVelocityMax;
    sim.sizeStart = authored.sizeStart;
    sim.sizeEnd = authored.sizeEnd;
    sim.colorStart = authored.colorStart;
    sim.colorEnd = authored.colorEnd;
    sim.texturePath = authored.texturePath;
    sim.layer = authored.layer;
    sim.additive = authored.additive;

    if (sim.maxParticles >= 0 && sim.particles.size() > static_cast<std::size_t>(sim.maxParticles)) {
        sim.particles.resize(static_cast<std::size_t>(sim.maxParticles));
    }
}

} // namespace

void ViewportWindow::setParticlePreviewActive(kaira::shared::EntityId entityId, bool active)
{
    if (!active || entityId == kaira::shared::kInvalidEntityId) {
        clearParticlePreview();
        return;
    }
    if (!m_particlePreview.active || m_particlePreview.entityId != entityId) {
        m_particlePreview = {};
        m_particlePreview.active = true;
        m_particlePreview.entityId = entityId;
        m_particlePreview.timer.start();
    }
    if (isExposed() && m_engine.isInitialized()) {
        renderNow();
    }
}

void ViewportWindow::restartParticlePreview(kaira::shared::EntityId entityId)
{
    if (entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (!m_particlePreview.active || m_particlePreview.entityId != entityId) {
        m_particlePreview = {};
        m_particlePreview.active = true;
        m_particlePreview.entityId = entityId;
        m_particlePreview.timer.start();
    }
    m_particlePreview.restartPending = true;
    if (isExposed() && m_engine.isInitialized()) {
        renderNow();
    }
}

void ViewportWindow::burstParticlePreview(kaira::shared::EntityId entityId)
{
    if (entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (!m_particlePreview.active || m_particlePreview.entityId != entityId) {
        m_particlePreview = {};
        m_particlePreview.active = true;
        m_particlePreview.entityId = entityId;
        m_particlePreview.timer.start();
    }
    m_particlePreview.burstPending = true;
    if (isExposed() && m_engine.isInitialized()) {
        renderNow();
    }
}

void ViewportWindow::clearParticlePreview()
{
    m_particlePreview = {};
    if (isExposed() && m_engine.isInitialized()) {
        renderNow();
    }
}

void ViewportWindow::applyParticlePreview()
{
    if (!m_particlePreview.active || m_scene == nullptr) {
        return;
    }

    const auto *authoredEntity = m_scene->findEntity(m_particlePreview.entityId);
    const auto *authoredEmitter = authoredEntity ? authoredEntity->getComponent<kaira::shared::ParticleEmitter2DComponent>() : nullptr;
    auto &runtimeScene = m_engine.runtimeScene();
    const entt::entity handle = runtimeScene.findEntity(m_particlePreview.entityId);
    if (authoredEmitter == nullptr || handle == entt::null || !runtimeScene.registry().valid(handle)) {
        m_particlePreview = {};
        return;
    }

    auto *runtimeEmitter = runtimeScene.registry().try_get<kaira::runtime::ParticleEmitter2DComponent>(handle);
    if (runtimeEmitter == nullptr) {
        m_particlePreview = {};
        return;
    }

    if (!m_particlePreview.initialized) {
        m_particlePreview.simState = *runtimeEmitter;
        syncAuthoredToParticlePreview(*authoredEmitter, m_particlePreview.simState);
        *runtimeEmitter = m_particlePreview.simState;
        kaira::runtime::initializeParticleEmitters(runtimeScene);
        m_particlePreview.simState = *runtimeEmitter;
        m_particlePreview.initialized = true;
        m_particlePreview.timer.restart();
    } else {
        syncAuthoredToParticlePreview(*authoredEmitter, m_particlePreview.simState);
        *runtimeEmitter = m_particlePreview.simState;
    }

    if (m_particlePreview.restartPending) {
        m_particlePreview.restartPending = false;
        runtimeEmitter->emitting = true;
        kaira::runtime::restartParticleEmitter(runtimeScene, handle);
    }
    if (m_particlePreview.burstPending) {
        m_particlePreview.burstPending = false;
        const int count = (runtimeEmitter->burstCount > 0) ? runtimeEmitter->burstCount : 10;
        kaira::runtime::emitParticleBurst(runtimeScene, handle, count);
    }

    const double dt = std::min(static_cast<double>(m_particlePreview.timer.restart()) / 1000.0, 0.05);
    if (dt > 0.0) {
        kaira::runtime::updateParticleEmitters(runtimeScene, dt, nullptr);
    }
    m_particlePreview.simState = *runtimeEmitter;
}

void ViewportWindow::exposeEvent(QExposeEvent * /*event*/)
{
    if (!isExposed()) {
        return;
    }

    if (!m_engine.isInitialized() && !m_initFailed) {
        if (!initEngine()) {
            m_initFailed = true;
            return;
        }
    }

    renderNow();
}

void ViewportWindow::resizeEvent(QResizeEvent *event)
{
    QWindow::resizeEvent(event);

    if (m_engine.isInitialized()) {
        const qreal dpr = devicePixelRatio();
        const auto w = static_cast<uint32_t>(qMax(0, qRound(event->size().width() * dpr)));
        const auto h = static_cast<uint32_t>(qMax(0, qRound(event->size().height() * dpr)));
        m_engine.resize(w, h);
    }
}

bool ViewportWindow::event(QEvent *event)
{
    if (event->type() == QEvent::UpdateRequest) {
        renderNow();
        return true;
    }
    if (event->type() == QEvent::NativeGesture && m_engine.isInitialized()) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            const qreal dpr = devicePixelRatio();
            const QPointF pos = gesture->position() * dpr;
            const float factor = static_cast<float>(1.0 + gesture->value());
            zoomAt(pos, factor);
            event->accept();
            return true;
        }
    }
    return QWindow::event(event);
}

void ViewportWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && (m_isDraggingGizmo || m_isMarqueeSelecting || m_marqueePending)) {
        if (m_isDraggingGizmo) {
            cancelGizmoDrag();
        }
        cancelMarquee();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = true;
        if (!m_isPanning) {
            setCursor(Qt::OpenHandCursor);
        }
    }
    if (m_engine.isInitialized()) {
        const auto key = qtKeyToKeyCode(event->key());
        if (key != kaira::runtime::KeyCode::Unknown) {
            m_engine.forwardKeyEvent(key, true, event->isAutoRepeat());
        }
        const QString text = event->text();
        if (!text.isEmpty() && !event->isAutoRepeat()) {
            const QByteArray utf8 = text.toUtf8();
            m_engine.forwardTextInput(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
        }
    }
    QWindow::keyPressEvent(event);
}

void ViewportWindow::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = false;
        if (!m_isPanning) {
            unsetCursor();
        }
    }
    if (m_engine.isInitialized()) {
        const auto key = qtKeyToKeyCode(event->key());
        if (key != kaira::runtime::KeyCode::Unknown) {
            m_engine.forwardKeyEvent(key, false, false);
        }
    }
    QWindow::keyReleaseEvent(event);
}

void ViewportWindow::mousePressEvent(QMouseEvent *event)
{
    if (m_engine.isInitialized()) {
        const qreal dpr = devicePixelRatio();
        const QPointF pos = event->position() * dpr;
        m_lastMousePos = pos;
        m_hasLastMousePos = true;

        if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_spaceHeld)) {
            m_isPanning = true;
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }

        if (event->button() == Qt::RightButton && (m_isDraggingGizmo || m_isMarqueeSelecting || m_marqueePending)) {
            if (m_isDraggingGizmo) {
                cancelGizmoDrag();
            }
            cancelMarquee();
            event->accept();
            return;
        }

        if (event->button() == Qt::LeftButton) {
            if (m_scene != nullptr) {
                const kaira::shared::Vec2 worldPos = screenToWorld(pos);
                const GizmoHandle handle = ViewportTools::hitTest(m_activeTool, *m_scene, m_selectedEntityIds, m_engine.camera(), worldPos);
                if (handle != GizmoHandle::None) {
                    m_dragState = ViewportTools::beginMultiDrag(handle, *m_scene, m_selectedEntityIds, worldPos);
                    if (!m_dragState.entries.empty()) {
                        m_isDraggingGizmo = true;
                        m_hoveredHandle = handle;
                        updateHoverCursor();
                        event->accept();
                        return;
                    }
                }
            }
            m_marqueePending = true;
            m_isMarqueeSelecting = false;
            m_marqueeStartPos = pos;
            m_marqueeCurrentPos = pos;
            m_marqueeModifiers = event->modifiers();
        }

        const auto button = qtButtonToMouseButton(event->button());
        if (button != kaira::runtime::MouseButton::Count) {
            m_engine.forwardMouseButtonEvent(button, true, static_cast<float>(pos.x()), static_cast<float>(pos.y()));
        }
    }
    QWindow::mousePressEvent(event);
}

void ViewportWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_isPanning && (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)) {
        m_isPanning = false;
        if (m_spaceHeld) {
            setCursor(Qt::OpenHandCursor);
        } else {
            updateHoverCursor();
        }
        event->accept();
        return;
    }

    if (m_isDraggingGizmo && event->button() == Qt::LeftButton) {
        commitGizmoDrag();
        event->accept();
        return;
    }

    if ((m_isMarqueeSelecting || m_marqueePending) && event->button() == Qt::LeftButton) {
        const qreal dpr = devicePixelRatio();
        const QPointF pos = event->position() * dpr;
        const bool wasMarquee = m_isMarqueeSelecting;
        const QPointF startPos = m_marqueeStartPos;
        const Qt::KeyboardModifiers modifiers = m_marqueeModifiers;
        cancelMarquee();
        if (wasMarquee) {
            applyMarqueeSelection(startPos, pos, modifiers);
        } else {
            applySingleClickSelection(pickEntityAt(pos), modifiers);
        }
    }

    if (m_engine.isInitialized()) {
        const auto button = qtButtonToMouseButton(event->button());
        if (button != kaira::runtime::MouseButton::Count) {
            const qreal dpr = devicePixelRatio();
            const QPointF pos = event->position() * dpr;
            m_engine.forwardMouseButtonEvent(button, false, static_cast<float>(pos.x()), static_cast<float>(pos.y()));
            m_lastMousePos = pos;
            m_hasLastMousePos = true;
        }
    }
    QWindow::mouseReleaseEvent(event);
}

void ViewportWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (m_engine.isInitialized()) {
        const qreal dpr = devicePixelRatio();
        const QPointF pos = event->position() * dpr;
        const QPointF delta = m_hasLastMousePos ? (pos - m_lastMousePos) : QPointF(0.0, 0.0);
        m_lastMousePos = pos;
        m_hasLastMousePos = true;

        if (m_isPanning) {
            panByPixels(delta);
            event->accept();
            return;
        }

        if (m_isDraggingGizmo && m_scene != nullptr) {
            const bool snap = event->modifiers().testFlag(Qt::ShiftModifier);
            const bool uniformScale = event->modifiers().testFlag(Qt::ControlModifier);
            const kaira::shared::Vec2 worldPos = screenToWorld(pos);
            const auto updated = ViewportTools::applyMultiDrag(m_dragState, worldPos, snap, uniformScale);
            std::vector<kaira::shared::EntityId> changedIds;
            changedIds.reserve(updated.size());
            for (const auto &[entityId, transform] : updated) {
                if (auto *entity = m_scene->findEntity(entityId)) {
                    entity->transform = transform;
                    changedIds.push_back(entityId);
                }
            }
            if (!changedIds.empty()) {
                Q_EMIT entitiesTransformChanged(changedIds);
                if (changedIds.size() == 1) {
                    Q_EMIT entityTransformChanged(changedIds.front());
                }
            }
            event->accept();
            return;
        }

        if (m_marqueePending) {
            m_marqueeCurrentPos = pos;
            if (!m_isMarqueeSelecting) {
                const QPointF dragDelta = pos - m_marqueeStartPos;
                if (std::hypot(dragDelta.x(), dragDelta.y()) >= kMarqueeDragThresholdPx * devicePixelRatio()) {
                    m_isMarqueeSelecting = true;
                }
            }
            event->accept();
            return;
        }

        if (m_scene != nullptr && !m_spaceHeld) {
            const GizmoHandle hovered = ViewportTools::hitTest(m_activeTool, *m_scene, m_selectedEntityIds, m_engine.camera(), screenToWorld(pos));
            if (hovered != m_hoveredHandle) {
                m_hoveredHandle = hovered;
                updateHoverCursor();
            }
        }

        m_engine.forwardMouseMotion(static_cast<float>(pos.x()), static_cast<float>(pos.y()), static_cast<float>(delta.x()), static_cast<float>(delta.y()));
    }
    QWindow::mouseMoveEvent(event);
}

void ViewportWindow::wheelEvent(QWheelEvent *event)
{
    if (m_engine.isInitialized()) {
        const qreal dpr = devicePixelRatio();
        const QPoint pixelDelta = event->pixelDelta();
        const QPoint angleDelta = event->angleDelta();
        const bool ctrlHeld = event->modifiers().testFlag(Qt::ControlModifier);

        if (!ctrlHeld && !pixelDelta.isNull()) {
            // two-finger touchpad scroll pans the camera
            panByPixels(QPointF(pixelDelta) * dpr);
        } else if (!angleDelta.isNull()) {
            const float steps = static_cast<float>(angleDelta.y()) / 120.0f;
            if (steps != 0.0f) {
                const float zoomStep = static_cast<float>(KairaEditorSettings::zoomStep());
                const float factor = std::pow(zoomStep, steps);
                zoomAt(event->position() * dpr, factor);
            }
        }
        event->accept();
        return;
    }
    QWindow::wheelEvent(event);
}

void ViewportWindow::focusOutEvent(QFocusEvent *event)
{
    if (m_isDraggingGizmo) {
        cancelGizmoDrag();
    }
    cancelMarquee();
    m_hasLastMousePos = false;
    m_isPanning = false;
    m_spaceHeld = false;
    m_hoveredHandle = GizmoHandle::None;
    unsetCursor();
    if (m_engine.isInitialized()) {
        m_engine.forwardFocusLost();
    }
    QWindow::focusOutEvent(event);
}

bool ViewportWindow::initEngine()
{
    const auto handle = nativeHandle();
    if (handle.system == kaira::runtime::NativeWindowSystem::None) {
        return false;
    }
    if (!m_engine.initEmbedded(handle)) {
        return false;
    }
    // design-time viewport previews the scene without executing gameplay scripts
    m_engine.setScriptsEnabled(false);
    m_engine.setUseSceneCamera(false);
    m_engine.camera().zoom = kDefaultViewportZoom;
    m_engine.setCollisionDebugOptions(m_collisionDebugOptions);
    m_engine.physics().setGravity(m_gravity);
    if (m_scriptLogCallback) {
        m_engine.scripts().setLogCallback(m_scriptLogCallback);
    }
    return true;
}

void ViewportWindow::setCollisionDebugOptions(const kaira::runtime::CollisionDebugOptions &options)
{
    m_collisionDebugOptions = options;
    if (m_engine.isInitialized()) {
        m_engine.setCollisionDebugOptions(options);
    }
    requestUpdate();
}

void ViewportWindow::setScriptLogCallback(kaira::runtime::ScriptEngine::LogCallback callback)
{
    m_scriptLogCallback = std::move(callback);
    if (m_engine.isInitialized()) {
        m_engine.scripts().setLogCallback(m_scriptLogCallback);
    }
}

kaira::runtime::NativeWindowHandle ViewportWindow::nativeHandle() const
{
    return nativeWindowHandleFor(this);
}

void ViewportWindow::setPropertyAnimationPreview(kaira::shared::EntityId ownerEntityId, const QString &clipName, double time)
{
    if (ownerEntityId == kaira::shared::kInvalidEntityId || clipName.isEmpty()) {
        clearPropertyAnimationPreview();
        return;
    }
    m_animPreview.active = true;
    m_animPreview.ownerEntityId = ownerEntityId;
    m_animPreview.clipName = clipName.toStdString();
    m_animPreview.time = std::max(0.0, time);
    requestUpdate();
}

void ViewportWindow::clearPropertyAnimationPreview()
{
    if (!m_animPreview.active) {
        return;
    }
    m_animPreview = {};
    requestUpdate();
}

void ViewportWindow::applyPropertyAnimationPreview()
{
    if (!m_animPreview.active || m_scene == nullptr) {
        return;
    }
    auto &runtimeScene = m_engine.runtimeScene();
    const entt::entity runtimeEntity = runtimeScene.findEntity(m_animPreview.ownerEntityId);
    if (runtimeEntity == entt::null || !runtimeScene.registry().valid(runtimeEntity)) {
        return;
    }
    auto *player = runtimeScene.registry().try_get<kaira::runtime::AnimationPlayerComponent>(runtimeEntity);
    if (player == nullptr) {
        return;
    }
    player->currentClip = m_animPreview.clipName;
    kaira::runtime::seekPropertyAnimation(runtimeScene, runtimeEntity, m_animPreview.time);
}

void ViewportWindow::renderNow()
{
    if (!isExposed() || !m_engine.isInitialized()) {
        return;
    }

    instantiateCurrentScene();
    applyPropertyAnimationPreview();
    applyParticlePreview();
    m_engine.clearOverlays();
    if (m_scene != nullptr) {
        if (m_collisionDebugOptions.enabled) {
            m_engine.physics().syncFromScene(m_engine.runtimeScene(), &m_engine.resources());
            m_engine.drawCollisionDebugOverlays();
        }
        // hide selection/gizmos during active property animation preview so they do not lag at the rest transform
        if (!m_animPreview.active) {
            ViewportTools::drawSelectionAndGizmo(m_engine,
                                                 m_activeTool,
                                                 *m_scene,
                                                 m_selectedEntityIds,
                                                 m_hoveredHandle,
                                                 m_isDraggingGizmo ? m_dragState.handle : GizmoHandle::None);
        }
        if (m_isMarqueeSelecting) {
            ViewportTools::drawMarqueeRect(m_engine, screenToWorld(m_marqueeStartPos), screenToWorld(m_marqueeCurrentPos));
        }
    }
    m_engine.renderFrame();
    m_engine.pollEvents();
    requestUpdate();
}

void ViewportWindow::panByPixels(const QPointF &pixelDelta)
{
    auto &cam = m_engine.camera();
    const float safeZoom = std::max(cam.zoom, 0.0001f);
    cam.position.x -= static_cast<float>(pixelDelta.x()) / safeZoom;
    cam.position.y += static_cast<float>(pixelDelta.y()) / safeZoom;
}

void ViewportWindow::zoomAt(const QPointF &pixelPos, float factor)
{
    auto &cam = m_engine.camera();
    const kaira::shared::Vec2 screenPos{static_cast<float>(pixelPos.x()), static_cast<float>(pixelPos.y())};
    const kaira::shared::Vec2 worldBefore = cam.screenToWorld(screenPos);
    cam.zoom = std::clamp(cam.zoom * factor, kMinViewportZoom, kMaxViewportZoom);
    const kaira::shared::Vec2 worldAfter = cam.screenToWorld(screenPos);
    cam.position += (worldBefore - worldAfter);
}

kaira::shared::Vec2 ViewportWindow::screenToWorld(const QPointF &pixelPos) const
{
    return m_engine.camera().screenToWorld({static_cast<float>(pixelPos.x()), static_cast<float>(pixelPos.y())});
}

void ViewportWindow::cancelMarquee()
{
    m_marqueePending = false;
    m_isMarqueeSelecting = false;
    m_marqueeModifiers = Qt::NoModifier;
}

void ViewportWindow::applySingleClickSelection(kaira::shared::EntityId picked, Qt::KeyboardModifiers modifiers)
{
    const bool toggle = modifiers.testFlag(Qt::ControlModifier);
    const bool add = modifiers.testFlag(Qt::ShiftModifier);

    if (toggle) {
        if (picked != kaira::shared::kInvalidEntityId) {
            auto it = std::find(m_selectedEntityIds.begin(), m_selectedEntityIds.end(), picked);
            if (it != m_selectedEntityIds.end()) {
                m_selectedEntityIds.erase(it);
            } else {
                m_selectedEntityIds.push_back(picked);
            }
        }
    } else if (add) {
        if (picked != kaira::shared::kInvalidEntityId
            && std::find(m_selectedEntityIds.begin(), m_selectedEntityIds.end(), picked) == m_selectedEntityIds.end()) {
            m_selectedEntityIds.push_back(picked);
        }
    } else {
        m_selectedEntityIds.clear();
        if (picked != kaira::shared::kInvalidEntityId) {
            m_selectedEntityIds.push_back(picked);
        }
    }

    Q_EMIT entitiesSelected(m_selectedEntityIds);
    Q_EMIT entitySelected(m_selectedEntityIds.empty() ? kaira::shared::kInvalidEntityId : m_selectedEntityIds.back());
}

void ViewportWindow::applyMarqueeSelection(const QPointF &startPos, const QPointF &endPos, Qt::KeyboardModifiers modifiers)
{
    if (m_scene == nullptr) {
        return;
    }
    const auto picked = ViewportTools::pickEntitiesInRect(*m_scene, screenToWorld(startPos), screenToWorld(endPos));
    const bool toggle = modifiers.testFlag(Qt::ControlModifier);
    const bool add = modifiers.testFlag(Qt::ShiftModifier);

    if (toggle) {
        for (const auto id : picked) {
            auto it = std::find(m_selectedEntityIds.begin(), m_selectedEntityIds.end(), id);
            if (it != m_selectedEntityIds.end()) {
                m_selectedEntityIds.erase(it);
            } else {
                m_selectedEntityIds.push_back(id);
            }
        }
    } else if (add) {
        for (const auto id : picked) {
            if (std::find(m_selectedEntityIds.begin(), m_selectedEntityIds.end(), id) == m_selectedEntityIds.end()) {
                m_selectedEntityIds.push_back(id);
            }
        }
    } else {
        m_selectedEntityIds = SelectionUtils::normalizeSelection(picked);
    }

    Q_EMIT entitiesSelected(m_selectedEntityIds);
    Q_EMIT entitySelected(m_selectedEntityIds.empty() ? kaira::shared::kInvalidEntityId : m_selectedEntityIds.back());
}

void ViewportWindow::cancelGizmoDrag()
{
    if (!m_isDraggingGizmo) {
        return;
    }
    std::vector<kaira::shared::EntityId> restoredIds;
    if (m_scene != nullptr) {
        restoredIds.reserve(m_dragState.entries.size());
        for (const auto &entry : m_dragState.entries) {
            if (auto *entity = m_scene->findEntity(entry.entityId)) {
                entity->transform = entry.startTransform;
                restoredIds.push_back(entry.entityId);
            }
        }
    }
    m_isDraggingGizmo = false;
    m_dragState = {};
    updateHoverCursor();
    if (!restoredIds.empty()) {
        Q_EMIT entitiesTransformChanged(restoredIds);
        if (restoredIds.size() == 1) {
            Q_EMIT entityTransformChanged(restoredIds.front());
        }
    }
}

void ViewportWindow::commitGizmoDrag()
{
    if (!m_isDraggingGizmo) {
        return;
    }
    std::vector<EntityTransformEntry> entries;
    entries.reserve(m_dragState.entries.size());
    if (m_scene != nullptr) {
        for (const auto &entry : m_dragState.entries) {
            if (auto *entity = m_scene->findEntity(entry.entityId)) {
                const auto oldTransform = entry.startTransform;
                const auto newTransform = entity->transform;
                entity->transform = oldTransform;
                const bool changed = oldTransform.position != newTransform.position || oldTransform.rotation != newTransform.rotation
                    || oldTransform.scale != newTransform.scale;
                if (changed) {
                    entries.push_back({entry.entityId, oldTransform, newTransform});
                }
            }
        }
    }

    m_isDraggingGizmo = false;
    m_dragState = {};
    updateHoverCursor();

    if (entries.empty()) {
        return;
    }

    if (m_undoStack != nullptr) {
        if (entries.size() == 1) {
            const auto &e = entries.front();
            m_undoStack->push(new SetTransformCommand(m_scene, e.entityId, e.oldTransform, e.newTransform, [this](kaira::shared::EntityId id) {
                Q_EMIT entitiesTransformChanged({id});
                Q_EMIT entityTransformChanged(id);
                Q_EMIT sceneModified();
            }));
        } else {
            m_undoStack->push(new SetTransformsCommand(
                m_scene,
                std::move(entries),
                i18np("Change Transform", "Change Transform (%1 Entities)", static_cast<int>(entries.size())),
                [this](const auto &ids) {
                    Q_EMIT entitiesTransformChanged(ids);
                    if (ids.size() == 1) {
                        Q_EMIT entityTransformChanged(ids.front());
                    }
                    Q_EMIT sceneModified();
                },
                false));
        }
        return;
    }

    std::vector<kaira::shared::EntityId> changedIds;
    changedIds.reserve(entries.size());
    for (const auto &entry : entries) {
        if (auto *entity = m_scene->findEntity(entry.entityId)) {
            entity->transform = entry.newTransform;
            changedIds.push_back(entry.entityId);
        }
    }
    if (!changedIds.empty()) {
        Q_EMIT entitiesTransformChanged(changedIds);
        if (changedIds.size() == 1) {
            Q_EMIT entityTransformChanged(changedIds.front());
        }
        Q_EMIT sceneModified();
    }
}

void ViewportWindow::updateHoverCursor()
{
    if (m_spaceHeld) {
        setCursor(Qt::OpenHandCursor);
        return;
    }
    const GizmoHandle active = m_isDraggingGizmo ? m_dragState.handle : m_hoveredHandle;
    switch (active) {
    case GizmoHandle::MoveX:
    case GizmoHandle::MoveY:
    case GizmoHandle::MoveXY:
    case GizmoHandle::ScaleX:
    case GizmoHandle::ScaleY:
    case GizmoHandle::ScaleUniform:
        setCursor(Qt::SizeAllCursor);
        break;
    case GizmoHandle::RotateRing:
        setCursor(Qt::CrossCursor);
        break;
    case GizmoHandle::None:
        unsetCursor();
        break;
    }
}

kaira::shared::EntityId ViewportWindow::pickEntityAt(const QPointF &pixelPos) const
{
    if (m_scene == nullptr) {
        return kaira::shared::kInvalidEntityId;
    }

    const auto &cam = m_engine.camera();
    const kaira::shared::Vec2 worldPos = screenToWorld(pixelPos);
    const float fallbackRadius = 12.0f / std::max(cam.zoom, 0.0001f);

    for (auto it = m_scene->entities.rbegin(); it != m_scene->entities.rend(); ++it) {
        const kaira::shared::Mat3 worldMat = m_scene->worldMatrix(it->id);
        const float det = glm::determinant(worldMat);
        if (std::abs(det) < 1e-6f) {
            continue;
        }
        const glm::vec3 local = glm::inverse(worldMat) * glm::vec3(worldPos.x, worldPos.y, 1.0f);
        if (const auto *sprite = it->getComponent<kaira::shared::SpriteComponent>()) {
            const float halfW = sprite->size.x * 0.5f;
            const float halfH = sprite->size.y * 0.5f;
            if (std::abs(local.x) <= halfW && std::abs(local.y) <= halfH) {
                return it->id;
            }
            continue;
        }
        if (const auto *collider = it->getComponent<kaira::shared::Collider2DComponent>()) {
            const float lx = local.x - collider->offset.x;
            const float ly = local.y - collider->offset.y;
            if (collider->shape == kaira::shared::Collider2DShape::Box) {
                if (std::abs(lx) <= collider->size.x * 0.5f && std::abs(ly) <= collider->size.y * 0.5f) {
                    return it->id;
                }
            } else if (std::hypot(lx, ly) <= collider->radius) {
                return it->id;
            }
            continue;
        }
        const kaira::shared::Vec2 origin{worldMat[2][0], worldMat[2][1]};
        if (std::hypot(worldPos.x - origin.x, worldPos.y - origin.y) <= fallbackRadius) {
            return it->id;
        }
    }
    return kaira::shared::kInvalidEntityId;
}
