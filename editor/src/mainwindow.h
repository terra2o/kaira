// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "updateversion.h"

#include <kaira/shared/project.hpp>
#include <kaira/shared/scene.hpp>

#include <KXmlGuiWindow>
#include <QList>
#include <QString>

class QWidget;
class QVBoxLayout;

class AnimationTimelineWidget;
class FileSystemWidget;
class InspectorWidget;
class JobManager;
class KMessageWidget;
class KRecentFilesAction;
class OutputLogWidget;
class ProjectBuilder;
struct ProjectBuildOptions;
class QAction;
class QActionGroup;
class QDockWidget;
class QProcess;
class QStackedWidget;
class QTabBar;
class QTimer;
class QUndoGroup;
class QUndoStack;
class QUrl;
class SceneHierarchyWidget;
class ScriptEditorWidget;
class ToolRunner;
class UiWorkspaceWidget;
class UpdateChecker;
class UpdateInstaller;
class ViewportWindow;

class MainWindow : public KXmlGuiWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    bool queryClose() override;

private Q_SLOTS:
    void onNewProject();
    void onOpenProject();
    void onOpenRecentProject(const QUrl &url);
    bool onSaveProject();
    bool onSaveAll();
    bool onSaveProjectAs();
    void onBuildProject();
    void onExportProject();
    void onRunExportedPack();
    void onRunAssetPipeline();
    void onProjectSettings();
    void onCloseProject();
    void onNewScene();
    void onOpenScene();
    bool onSaveScene();
    bool onSaveSceneAs();
    void onPlayProject();
    void onPlayCurrentScene();
    void onStopProject();
    void onSceneModified();
    void onOpenSceneFromBrowser(const QString &path);
    void onSceneTabChanged(int index);
    void onSceneTabCloseRequested(int index);
    void onSceneTabMoved(int from, int to);
    void onOpenFileInScriptEditor(const QString &path);
    void onPreviewUiDocument(const QString &path);
    void onPreviewFont(const QString &path);
    void onSwitchToViewport();
    void onSwitchToScriptEditor();
    void onSwitchToUiWorkspace();
    void onOpenSettings();
    void onSettingsChanged();
    void onCheckForUpdates();

private:
    struct OpenSceneTab {
        kaira::shared::Scene scene;
        QString path;
        QUndoStack *undoStack = nullptr;
        bool isDirty = false;
    };

    void setupSceneTabs(QVBoxLayout *parentLayout);
    QUndoStack *createSceneUndoStack();
    void bindActiveUndoStack(QUndoStack *stack);
    void syncActiveSceneTab();
    void switchToSceneTab(int index);
    void updateSceneTabBar();
    QString sceneTabTitle(const OpenSceneTab &tab) const;
    int findSceneTabByPath(const QString &absolutePath) const;
    bool openSceneInTab(const QString &path);
    bool loadSceneInto(const QString &path, kaira::shared::Scene &outScene, QString &outAbsolutePath);
    bool hasAnyDirtySceneTab() const;
    void resetSceneTabsToSingle(kaira::shared::Scene scene, const QString &path, bool dirty);

    void setupViewport();
    void setupViewportToolbar(QVBoxLayout *parentLayout);
    void setupWorkspaceSwitcher(QVBoxLayout *parentLayout);
    void setupDocks();
    void setupActions();
    void setupDockToggleActions();
    void setupSceneActions();
    void setupDebugActions();
    void setupRunnerProcess();
    void setupUpdater();
    void startUpdateCheck(bool manual);
    void showUpdateBanner(const updater::ReleaseInfo &release);
    void startUpdateInstall();
    void applySettings();
    void applyCollisionDebugSettings();
    void commitFocusedInput();
    void updateWindowTitle();
    void updateActionStates();
    void resetSceneView();
    bool maybeSaveChanges();
    bool saveProjectAndScene();
    bool saveProjectManifestToPath(const QString &path);
    bool saveAllDirtyScenes();
    QString projectDir() const;
    QString resolveScenePath(const QString &path) const;
    QString findRuntimeRunner() const;
    QString resolveKairaSourceDir() const;
    ProjectBuildOptions currentBuildOptions() const;
    bool isCppProject() const;
    void launchExecutable(const QString &executablePath, bool isCustomCppBinary, const QString &sceneOverridePath = QString());
    bool openProjectFromPath(const QString &path);
    bool saveProjectToPath(const QString &path);
    bool loadSceneFromPath(const QString &path);
    bool saveSceneToPath(const QString &path);

    kaira::shared::Project m_project;
    QString m_projectPath;
    bool m_hasProject = false;
    bool m_projectDirty = false;
    bool m_isDirty = false;

    kaira::shared::Scene m_scene;
    QString m_scenePath;
    QList<OpenSceneTab> m_sceneTabs;
    int m_activeSceneTab = 0;
    bool m_updatingSceneTabs = false;
    QTabBar *m_sceneTabBar = nullptr;
    QUndoGroup *m_undoGroup = nullptr;
    QUndoStack *m_undoStack = nullptr;
    JobManager *m_jobManager = nullptr;
    ToolRunner *m_toolRunner = nullptr;
    ProjectBuilder *m_projectBuilder = nullptr;
    UpdateChecker *m_updateChecker = nullptr;
    UpdateInstaller *m_updateInstaller = nullptr;
    updater::InstallInfo m_installInfo;
    updater::ReleaseInfo m_availableUpdate;
    KMessageWidget *m_updateBanner = nullptr;
    bool m_launchAfterBuild = false;

    QAction *m_saveAction = nullptr;
    QAction *m_saveAllAction = nullptr;
    QAction *m_saveAsAction = nullptr;
    QAction *m_buildProjectAction = nullptr;
    QAction *m_exportProjectAction = nullptr;
    QAction *m_runPackAction = nullptr;
    QAction *m_runAssetPipelineAction = nullptr;
    QAction *m_projectSettingsAction = nullptr;
    QAction *m_closeProjectAction = nullptr;
    QAction *m_newSceneAction = nullptr;
    QAction *m_openSceneAction = nullptr;
    QAction *m_saveSceneAction = nullptr;
    QAction *m_saveSceneAsAction = nullptr;
    QAction *m_playAction = nullptr;
    QAction *m_playSceneAction = nullptr;
    QAction *m_stopAction = nullptr;
    QAction *m_debugShowCollisionsAction = nullptr;
    QAction *m_debugVisibleCollisionsOnRunAction = nullptr;
    QProcess *m_runnerProcess = nullptr;
    QTimer *m_autoSaveTimer = nullptr;
    KRecentFilesAction *m_recentProjectsAction = nullptr;

    ViewportWindow *m_viewportWindow = nullptr;
    QStackedWidget *m_centerStack = nullptr;
    ScriptEditorWidget *m_scriptEditor = nullptr;
    UiWorkspaceWidget *m_uiWorkspace = nullptr;
    QActionGroup *m_workspaceActionGroup = nullptr;
    QAction *m_view2DAction = nullptr;
    QAction *m_viewScriptAction = nullptr;
    QAction *m_viewUiAction = nullptr;
    QActionGroup *m_viewportToolGroup = nullptr;
    QAction *m_toolSelectAction = nullptr;
    QAction *m_toolMoveAction = nullptr;
    QAction *m_toolRotateAction = nullptr;
    QAction *m_toolScaleAction = nullptr;
    QDockWidget *m_sceneHierarchyDock = nullptr;
    QDockWidget *m_inspectorDock = nullptr;
    QDockWidget *m_assetBrowserDock = nullptr;
    QDockWidget *m_outputDock = nullptr;
    QDockWidget *m_animationDock = nullptr;
    SceneHierarchyWidget *m_hierarchyWidget = nullptr;
    InspectorWidget *m_inspectorWidget = nullptr;
    AnimationTimelineWidget *m_animationWidget = nullptr;
    FileSystemWidget *m_fileSystemWidget = nullptr;
    OutputLogWidget *m_outputWidget = nullptr;
};
