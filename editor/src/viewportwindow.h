// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/runtime/engine.hpp>
#include <kaira/shared/scene.hpp>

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
    bool event(QEvent *event) override;

private:
    bool initEngine();
    kaira::runtime::NativeWindowHandle nativeHandle() const;
    void renderNow();

    kaira::runtime::Engine m_engine;
    bool m_initFailed = false;
};
