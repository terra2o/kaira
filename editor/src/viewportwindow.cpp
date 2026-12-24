// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "viewportwindow.h"

#include <QEvent>
#include <QExposeEvent>
#include <QGuiApplication>
#include <QResizeEvent>
#include <QtGlobal>

#if defined(Q_OS_LINUX)
#include <QtGui/qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#endif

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
    requestUpdate();
}
