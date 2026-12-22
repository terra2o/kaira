// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <KXmlGuiWindow>

class QDockWidget;
class ViewportWindow;

class MainWindow : public KXmlGuiWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override = default;

private:
    void setupViewport();
    void setupDocks();
    void setupActions();

    ViewportWindow *m_viewportWindow = nullptr;
    QDockWidget *m_sceneHierarchyDock = nullptr;
    QDockWidget *m_inspectorDock = nullptr;
    QDockWidget *m_assetBrowserDock = nullptr;
};
