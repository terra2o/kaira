// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <KXmlGuiWindow>
#include <QString>

class InspectorWidget;
class QDockWidget;
class SceneHierarchyWidget;
class ViewportWindow;

class MainWindow : public KXmlGuiWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override = default;

private Q_SLOTS:
    void onNewScene();
    void onOpenScene();
    bool onSaveScene();
    bool onSaveSceneAs();
    void onSceneModified();

private:
    void setupViewport();
    void setupDocks();
    void setupActions();
    void updateWindowTitle();
    bool saveSceneToPath(const QString &path);

    kaira::shared::Scene m_scene;
    QString m_currentScenePath;
    bool m_isDirty = false;

    ViewportWindow *m_viewportWindow = nullptr;
    QDockWidget *m_sceneHierarchyDock = nullptr;
    QDockWidget *m_inspectorDock = nullptr;
    QDockWidget *m_assetBrowserDock = nullptr;
    SceneHierarchyWidget *m_hierarchyWidget = nullptr;
    InspectorWidget *m_inspectorWidget = nullptr;
};
