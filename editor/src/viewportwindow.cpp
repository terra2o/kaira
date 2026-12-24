// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "viewportwindow.h"

#include <QEvent>
#include <QExposeEvent>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QWheelEvent>
#include <QtGlobal>

#if defined(Q_OS_LINUX)
#include <QtGui/qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace
{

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

void ViewportWindow::setScene(const kaira::shared::Scene *scene)
{
    m_engine.setScene(scene);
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
    return QWindow::event(event);
}

void ViewportWindow::keyPressEvent(QKeyEvent *event)
{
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
        const auto button = qtButtonToMouseButton(event->button());
        if (button != kaira::runtime::MouseButton::Count) {
            const qreal dpr = devicePixelRatio();
            const QPointF pos = event->position() * dpr;
            m_engine.forwardMouseButtonEvent(button, true, static_cast<float>(pos.x()), static_cast<float>(pos.y()));
            m_lastMousePos = pos;
            m_hasLastMousePos = true;
        }
    }
    QWindow::mousePressEvent(event);
}

void ViewportWindow::mouseReleaseEvent(QMouseEvent *event)
{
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
        m_engine.forwardMouseMotion(static_cast<float>(pos.x()),
                                    static_cast<float>(pos.y()),
                                    static_cast<float>(delta.x()),
                                    static_cast<float>(delta.y()));
    }
    QWindow::mouseMoveEvent(event);
}

void ViewportWindow::wheelEvent(QWheelEvent *event)
{
    if (m_engine.isInitialized()) {
        const QPoint angleDelta = event->angleDelta();
        const float dx = static_cast<float>(angleDelta.x()) / 120.0f;
        const float dy = static_cast<float>(angleDelta.y()) / 120.0f;
        m_engine.forwardMouseWheel(dx, dy);
    }
    QWindow::wheelEvent(event);
}

void ViewportWindow::focusOutEvent(QFocusEvent *event)
{
    m_hasLastMousePos = false;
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
    return m_engine.initEmbedded(handle);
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

void ViewportWindow::renderNow()
{
    if (!isExposed() || !m_engine.isInitialized()) {
        return;
    }

    m_engine.renderFrame();
    m_engine.pollEvents();
    requestUpdate();
}
