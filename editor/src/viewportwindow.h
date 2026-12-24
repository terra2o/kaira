// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/runtime/engine.hpp>
#include <kaira/shared/scene.hpp>

#include <QPointF>
#include <QWindow>

class ViewportWindow : public QWindow
{
    Q_OBJECT

public:
    explicit ViewportWindow(QWindow *parent = nullptr);
    ~ViewportWindow() override;

    /// sets a non-owning pointer to the scene rendered in the viewport
    void setScene(const kaira::shared::Scene *scene);

protected:
    void exposeEvent(QExposeEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool event(QEvent *event) override;

private:
    bool initEngine();
    kaira::runtime::NativeWindowHandle nativeHandle() const;
    void renderNow();

    kaira::runtime::Engine m_engine;
    QPointF m_lastMousePos;
    bool m_hasLastMousePos = false;
    bool m_initFailed = false;
};
