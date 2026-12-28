// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "viewportwindow.h"
#include "kairaeditorsettings.h"
#include "undocommands.h"

#include <kaira/runtime/property_animation.hpp>
#include <kaira/shared/scene_resolver.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KDirWatch>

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

#if defined(Q_OS_LINUX)
#include <QtGui/qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace
{

constexpr float kMinViewportZoom = 0.05f;
constexpr float kMaxViewportZoom = 100.0f;
constexpr float kDefaultViewportZoom = 50.0f;

kaira::runtime::KeyCode qtKeyToKeyCode(int qtKey)
{
    using kaira::runtime::KeyCode;
    switch (qtKey) {
    case Qt::Key_A:
        return KeyCode::A;
    case Qt::Key_B:
        return KeyCode::B;
    case Qt::Key_C:
        return KeyCode::C;
    case Qt::Key_D:
        return KeyCode::D;
    case Qt::Key_E:
        return KeyCode::E;
    case Qt::Key_F:
        return KeyCode::F;
    case Qt::Key_G:
        return KeyCode::G;
    case Qt::Key_H:
        return KeyCode::H;
    case Qt::Key_I:
        return KeyCode::I;
    case Qt::Key_J:
        return KeyCode::J;
    case Qt::Key_K:
        return KeyCode::K;
    case Qt::Key_L:
        return KeyCode::L;
    case Qt::Key_M:
        return KeyCode::M;
    case Qt::Key_N:
        return KeyCode::N;
    case Qt::Key_O:
        return KeyCode::O;
    case Qt::Key_P:
        return KeyCode::P;
    case Qt::Key_Q:
        return KeyCode::Q;
    case Qt::Key_R:
        return KeyCode::R;
    case Qt::Key_S:
        return KeyCode::S;
    case Qt::Key_T:
        return KeyCode::T;
    case Qt::Key_U:
        return KeyCode::U;
    case Qt::Key_V:
        return KeyCode::V;
    case Qt::Key_W:
        return KeyCode::W;
    case Qt::Key_X:
        return KeyCode::X;
    case Qt::Key_Y:
        return KeyCode::Y;
    case Qt::Key_Z:
        return KeyCode::Z;
    case Qt::Key_0:
        return KeyCode::Num0;
    case Qt::Key_1:
        return KeyCode::Num1;
    case Qt::Key_2:
        return KeyCode::Num2;
    case Qt::Key_3:
        return KeyCode::Num3;
    case Qt::Key_4:
        return KeyCode::Num4;
    case Qt::Key_5:
        return KeyCode::Num5;
    case Qt::Key_6:
        return KeyCode::Num6;
    case Qt::Key_7:
        return KeyCode::Num7;
    case Qt::Key_8:
        return KeyCode::Num8;
    case Qt::Key_9:
        return KeyCode::Num9;
    case Qt::Key_Escape:
        return KeyCode::Escape;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        return KeyCode::Enter;
    case Qt::Key_Space:
        return KeyCode::Space;
    case Qt::Key_Tab:
        return KeyCode::Tab;
    case Qt::Key_Backspace:
        return KeyCode::Backspace;
    case Qt::Key_Delete:
        return KeyCode::Delete;
    case Qt::Key_Up:
        return KeyCode::Up;
    case Qt::Key_Down:
        return KeyCode::Down;
    case Qt::Key_Left:
        return KeyCode::Left;
    case Qt::Key_Right:
        return KeyCode::Right;
    case Qt::Key_Shift:
        return KeyCode::LShift;
    case Qt::Key_Control:
        return KeyCode::LCtrl;
    case Qt::Key_Alt:
        return KeyCode::LAlt;
    case Qt::Key_F1:
        return KeyCode::F1;
    case Qt::Key_F2:
        return KeyCode::F2;
    case Qt::Key_F3:
        return KeyCode::F3;
    case Qt::Key_F4:
        return KeyCode::F4;
    case Qt::Key_F5:
        return KeyCode::F5;
    case Qt::Key_F6:
        return KeyCode::F6;
    case Qt::Key_F7:
        return KeyCode::F7;
    case Qt::Key_F8:
        return KeyCode::F8;
    case Qt::Key_F9:
        return KeyCode::F9;
    case Qt::Key_F10:
        return KeyCode::F10;
    case Qt::Key_F11:
        return KeyCode::F11;
    case Qt::Key_F12:
        return KeyCode::F12;
    default:
        return KeyCode::Unknown;
    }
}

kaira::runtime::MouseButton qtButtonToMouseButton(Qt::MouseButton button)
{
    using kaira::runtime::MouseButton;
    switch (button) {
    case Qt::LeftButton:
        return MouseButton::Left;
    case Qt::MiddleButton:
        return MouseButton::Middle;
    case Qt::RightButton:
        return MouseButton::Right;
    case Qt::BackButton:
        return MouseButton::X1;
    case Qt::ForwardButton:
        return MouseButton::X2;
    default:
        return MouseButton::Count;
    }
}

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
            return;
        }
    }

    m_engine.instantiateScene(*m_scene);
}

void ViewportWindow::setScene(kaira::shared::Scene *scene)
{
    if (m_isDraggingGizmo) {
        cancelGizmoDrag();
    }
    m_scene = scene;
    m_selectedEntityId = kaira::shared::kInvalidEntityId;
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
    if (m_selectedEntityId == id) {
        return;
    }
    if (m_isDraggingGizmo) {
        cancelGizmoDrag();
    }
    m_selectedEntityId = id;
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
    }

    if (reloaded && isExposed()) {
        renderNow();
    }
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
    if (event->key() == Qt::Key_Escape && m_isDraggingGizmo) {
        cancelGizmoDrag();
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

        if (event->button() == Qt::RightButton && m_isDraggingGizmo) {
            cancelGizmoDrag();
            event->accept();
            return;
        }

        if (event->button() == Qt::LeftButton) {
            if (m_scene != nullptr) {
                const kaira::shared::Vec2 worldPos = screenToWorld(pos);
                const GizmoHandle handle = ViewportTools::hitTest(m_activeTool, *m_scene, m_selectedEntityId, m_engine.camera(), worldPos);
                if (handle != GizmoHandle::None) {
                    m_dragState = ViewportTools::beginDrag(handle, *m_scene, m_selectedEntityId, worldPos);
                    m_isDraggingGizmo = true;
                    m_hoveredHandle = handle;
                    updateHoverCursor();
                    event->accept();
                    return;
                }
            }
            const kaira::shared::EntityId picked = pickEntityAt(pos);
            m_selectedEntityId = picked;
            Q_EMIT entitySelected(picked);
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
            if (auto *entity = m_scene->findEntity(m_dragState.entityId)) {
                entity->transform = ViewportTools::applyDrag(m_dragState, worldPos, snap, uniformScale);
                Q_EMIT entityTransformChanged(m_dragState.entityId);
            }
            event->accept();
            return;
        }

        if (m_scene != nullptr && !m_spaceHeld) {
            const GizmoHandle hovered = ViewportTools::hitTest(m_activeTool, *m_scene, m_selectedEntityId, m_engine.camera(), screenToWorld(pos));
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
    kaira::runtime::NativeWindowHandle handle{};
    const qreal dpr = devicePixelRatio();
    handle.width = static_cast<uint32_t>(qMax(0, qRound(width() * dpr)));
    handle.height = static_cast<uint32_t>(qMax(0, qRound(height() * dpr)));

#if defined(Q_OS_LINUX)
    if (auto *waylandApp = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) {
        if (auto *waylandWin = nativeInterface<QNativeInterface::Private::QWaylandWindow>()) {
            handle.system = kaira::runtime::NativeWindowSystem::Wayland;
            handle.display = waylandApp->display();
            handle.surface = waylandWin->surface();
            return handle;
        }
    }
    if (auto *x11App = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
        handle.system = kaira::runtime::NativeWindowSystem::X11;
        handle.display = x11App->connection();
        handle.window = static_cast<std::uintptr_t>(winId());
        return handle;
    }
#elif defined(Q_OS_WIN)
    handle.system = kaira::runtime::NativeWindowSystem::Win32;
    handle.display = GetModuleHandleW(nullptr);
    handle.window = static_cast<std::uintptr_t>(winId());
    return handle;
#elif defined(Q_OS_MACOS)
    // requires extracting a CAMetalLayer* from the NSView (winId())
    handle.system = kaira::runtime::NativeWindowSystem::Metal;
    return handle;
#endif

    return handle;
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
                                                 m_selectedEntityId,
                                                 m_hoveredHandle,
                                                 m_isDraggingGizmo ? m_dragState.handle : GizmoHandle::None);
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

void ViewportWindow::cancelGizmoDrag()
{
    if (!m_isDraggingGizmo) {
        return;
    }
    if (m_scene != nullptr) {
        if (auto *entity = m_scene->findEntity(m_dragState.entityId)) {
            entity->transform = m_dragState.startTransform;
            Q_EMIT entityTransformChanged(m_dragState.entityId);
        }
    }
    m_isDraggingGizmo = false;
    m_dragState = {};
    updateHoverCursor();
}

void ViewportWindow::commitGizmoDrag()
{
    if (!m_isDraggingGizmo) {
        return;
    }
    const auto entityId = m_dragState.entityId;
    const auto oldTransform = m_dragState.startTransform;
    kaira::shared::Transform newTransform = oldTransform;
    bool found = false;
    if (m_scene != nullptr) {
        if (auto *entity = m_scene->findEntity(entityId)) {
            newTransform = entity->transform;
            entity->transform = oldTransform;
            found = true;
        }
    }

    m_isDraggingGizmo = false;
    m_dragState = {};
    updateHoverCursor();

    if (!found) {
        return;
    }

    const bool changed =
        oldTransform.position != newTransform.position || oldTransform.rotation != newTransform.rotation || oldTransform.scale != newTransform.scale;
    if (!changed) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetTransformCommand(m_scene, entityId, oldTransform, newTransform, [this](kaira::shared::EntityId id) {
            Q_EMIT entityTransformChanged(id);
            Q_EMIT sceneModified();
        }));
    } else if (auto *entity = m_scene->findEntity(entityId)) {
        entity->transform = newTransform;
        Q_EMIT entityTransformChanged(entityId);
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
