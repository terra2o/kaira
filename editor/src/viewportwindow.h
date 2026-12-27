// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/runtime/engine.hpp>
#include <kaira/shared/scene.hpp>

#include <QPointF>
#include <QString>
#include <QWindow>

class ViewportWindow : public QWindow
{
    Q_OBJECT

public:
    explicit ViewportWindow(QWindow *parent = nullptr);
    ~ViewportWindow() override;

    /// sets a non-owning pointer to the scene rendered in the viewport
    void setScene(const kaira::shared::Scene *scene);
    /// sets the project root directory used to resolve relative asset paths
    void setProjectRoot(const QString &path);
    /// registers a callback receiving Lua script log and error messages
    void setScriptLogCallback(kaira::runtime::ScriptEngine::LogCallback callback);

Q_SIGNALS:
    /// emitted when the user clicks an entity in the viewport, or `kInvalidEntityId` on empty space
    void entitySelected(kaira::shared::EntityId id);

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
    void instantiateCurrentScene();
    kaira::runtime::NativeWindowHandle nativeHandle() const;
    void renderNow();
    void panByPixels(const QPointF &pixelDelta);
    void zoomAt(const QPointF &pixelPos, float factor);
    kaira::shared::EntityId pickEntityAt(const QPointF &pixelPos) const;

    kaira::runtime::Engine m_engine;
    const kaira::shared::Scene *m_scene = nullptr;
    QString m_projectRoot;
    kaira::runtime::ScriptEngine::LogCallback m_scriptLogCallback;
    QPointF m_lastMousePos;
    bool m_hasLastMousePos = false;
    bool m_isPanning = false;
    bool m_spaceHeld = false;
    bool m_initFailed = false;
};
