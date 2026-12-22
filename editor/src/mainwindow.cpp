// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mainwindow.h"
#include "inspectorwidget.h"
#include "scenehierarchywidget.h"
#include "viewportwindow.h"

#include <kaira/shared/project_serializer.hpp>

#include <KActionCollection>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KMessageBox>
#include <KRecentFilesAction>
#include <KSharedConfig>
#include <KStandardAction>

#include <QAction>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QListWidget>
#include <QUrl>
#include <QWidget>

MainWindow::MainWindow(QWidget *parent)
    : KXmlGuiWindow(parent)
{
    resize(1280, 720);

    setupViewport();
    setupDocks();
    setupActions();

    setupGUI(Default, QStringLiteral("kairaeditorui.rc"));
    setAutoSaveSettings();
    updateActionStates();
    updateWindowTitle();
}

MainWindow::~MainWindow()
{
    if (m_recentProjectsAction != nullptr) {
        m_recentProjectsAction->saveEntries(KSharedConfig::openConfig()->group(QStringLiteral("RecentProjects")));
    }
}

void MainWindow::setupViewport()
{
    m_viewportWindow = new ViewportWindow();
    auto *container = QWidget::createWindowContainer(m_viewportWindow, this);
    container->setObjectName(QStringLiteral("ViewportContainer"));
    container->setFocusPolicy(Qt::StrongFocus);
    setCentralWidget(container);
}

void MainWindow::setupDocks()
{
    // object names are required for dock state persistence via KConfig
    m_sceneHierarchyDock = new QDockWidget(i18n("Scene Hierarchy"), this);
    m_sceneHierarchyDock->setObjectName(QStringLiteral("SceneHierarchyDock"));
    m_hierarchyWidget = new SceneHierarchyWidget(&m_scene, m_sceneHierarchyDock);
    m_sceneHierarchyDock->setWidget(m_hierarchyWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_sceneHierarchyDock);

    m_inspectorDock = new QDockWidget(i18n("Inspector"), this);
    m_inspectorDock->setObjectName(QStringLiteral("InspectorDock"));
    m_inspectorWidget = new InspectorWidget(&m_scene, m_inspectorDock);
    m_inspectorDock->setWidget(m_inspectorWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_inspectorDock);

    m_assetBrowserDock = new QDockWidget(i18n("Asset Browser"), this);
    m_assetBrowserDock->setObjectName(QStringLiteral("AssetBrowserDock"));
    auto *assetList = new QListWidget(m_assetBrowserDock);
    assetList->setViewMode(QListView::IconMode);
    assetList->setResizeMode(QListView::Adjust);
    m_assetBrowserDock->setWidget(assetList);
    addDockWidget(Qt::LeftDockWidgetArea, m_assetBrowserDock);

    splitDockWidget(m_sceneHierarchyDock, m_assetBrowserDock, Qt::Vertical);

    connect(m_hierarchyWidget, &SceneHierarchyWidget::entitySelected, m_inspectorWidget, &InspectorWidget::setEntity);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::sceneModified, this, &MainWindow::onSceneModified);
    connect(m_inspectorWidget, &InspectorWidget::entityRenamed, m_hierarchyWidget, &SceneHierarchyWidget::refreshEntityName);
    connect(m_inspectorWidget, &InspectorWidget::sceneModified, this, &MainWindow::onSceneModified);
}

void MainWindow::setupActions()
{
    KActionCollection *actions = actionCollection();

    auto *newAction = KStandardAction::openNew(this, &MainWindow::onNewProject, actions);
    newAction->setText(i18n("New Project..."));

    auto *openAction = KStandardAction::open(this, &MainWindow::onOpenProject, actions);
    openAction->setText(i18n("Open Project..."));

    m_recentProjectsAction = KStandardAction::openRecent(this, &MainWindow::onOpenRecentProject, actions);
    m_recentProjectsAction->loadEntries(KSharedConfig::openConfig()->group(QStringLiteral("RecentProjects")));

    m_saveAction = KStandardAction::save(this, &MainWindow::onSaveProject, actions);
    m_saveAsAction = KStandardAction::saveAs(this, &MainWindow::onSaveProjectAs, actions);

    m_closeProjectAction = KStandardAction::close(this, &MainWindow::onCloseProject, actions);
    m_closeProjectAction->setText(i18n("Close Project"));

    KStandardAction::quit(this, &MainWindow::close, actions);

    auto *toggleHierarchy = m_sceneHierarchyDock->toggleViewAction();
    toggleHierarchy->setIcon(QIcon::fromTheme(QStringLiteral("view-list-tree")));
    actions->addAction(QStringLiteral("view_scene_hierarchy"), toggleHierarchy);

    auto *toggleInspector = m_inspectorDock->toggleViewAction();
    toggleInspector->setIcon(QIcon::fromTheme(QStringLiteral("document-properties")));
    actions->addAction(QStringLiteral("view_inspector"), toggleInspector);

    auto *toggleAssets = m_assetBrowserDock->toggleViewAction();
    toggleAssets->setIcon(QIcon::fromTheme(QStringLiteral("folder-open")));
    actions->addAction(QStringLiteral("view_asset_browser"), toggleAssets);

    auto *playAction = new QAction(QIcon::fromTheme(QStringLiteral("media-playback-start")), i18n("Play"), this);
    playAction->setEnabled(false);
    actions->addAction(QStringLiteral("scene_play"), playAction);

    auto *stopAction = new QAction(QIcon::fromTheme(QStringLiteral("media-playback-stop")), i18n("Stop"), this);
    stopAction->setEnabled(false);
    actions->addAction(QStringLiteral("scene_stop"), stopAction);
}

void MainWindow::onNewProject()
{
    bool ok = false;
    const QString projectName = QInputDialog::getText(this,
                                                      i18n("New Project"),
                                                      i18n("Project name:"),
                                                      QLineEdit::Normal,
                                                      QStringLiteral("NewGame"),
                                                      &ok)
                                    .trimmed();
    if (!ok || projectName.isEmpty()) {
        return;
    }

    const QString parentDir = QFileDialog::getExistingDirectory(this, i18n("Select Parent Directory"));
    if (parentDir.isEmpty()) {
        return;
    }

    const QString projectDirPath = QDir(parentDir).filePath(projectName);
    QDir dir;
    if (!dir.mkpath(projectDirPath)) {
        KMessageBox::error(this,
                           i18n("Could not create project directory:\n%1", projectDirPath),
                           i18n("Failed to Create Project"));
        return;
    }

    kaira::shared::Project created;
    created.formatVersion = kaira::shared::kProjectFormatVersion;
    created.name = projectName.toStdString();
    created.kairaVersion = KAIRA_VERSION;

    const QString manifestPath = QDir(projectDirPath).filePath(QString::fromLatin1(kaira::shared::kProjectManifestFilename));
    const auto result = kaira::shared::saveProject(created, manifestPath.toStdString());
    if (!result.ok) {
        KMessageBox::error(this,
                           QString::fromStdString(result.error),
                           i18n("Failed to Create Project"));
        return;
    }

    m_project = std::move(created);
    m_projectPath = QFileInfo(manifestPath).absoluteFilePath();
    m_hasProject = true;
    m_isDirty = false;
    m_recentProjectsAction->addUrl(QUrl::fromLocalFile(m_projectPath));
    updateActionStates();
    updateWindowTitle();
}

void MainWindow::onOpenProject()
{
    const QString path = QFileDialog::getOpenFileName(this,
                                                      i18n("Open Project"),
                                                      QString(),
                                                      i18n("Kaira Project (project.kaira *.kaira);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    openProjectFromPath(path);
}

void MainWindow::onOpenRecentProject(const QUrl &url)
{
    if (!url.isLocalFile()) {
        KMessageBox::error(this,
                           i18n("Only local project files are supported:\n%1", url.toDisplayString()),
                           i18n("Failed to Open Project"));
        return;
    }

    const QString path = url.toLocalFile();
    if (!openProjectFromPath(path)) {
        m_recentProjectsAction->removeUrl(url);
    }
}

bool MainWindow::openProjectFromPath(const QString &path)
{
    kaira::shared::Project loaded;
    const auto result = kaira::shared::loadProject(path.toStdString(), loaded);
    if (!result.ok) {
        KMessageBox::error(this,
                           i18n("Could not open project file:\n%1\n\n%2", path, QString::fromStdString(result.error)),
                           i18n("Failed to Open Project"));
        return false;
    }

    m_project = std::move(loaded);
    m_projectPath = QFileInfo(path).absoluteFilePath();
    m_hasProject = true;
    m_isDirty = false;
    m_recentProjectsAction->addUrl(QUrl::fromLocalFile(m_projectPath));
    updateActionStates();
    updateWindowTitle();
    return true;
}

bool MainWindow::onSaveProject()
{
    if (!m_hasProject) {
        return false;
    }

    if (m_projectPath.isEmpty()) {
        return onSaveProjectAs();
    }
    return saveProjectToPath(m_projectPath);
}

bool MainWindow::onSaveProjectAs()
{
    if (!m_hasProject) {
        return false;
    }

    const QString path = QFileDialog::getSaveFileName(this,
                                                      i18n("Save Project As"),
                                                      m_projectPath,
                                                      i18n("Kaira Project (project.kaira *.kaira);;All Files (*)"));
    if (path.isEmpty()) {
        return false;
    }

    QString targetPath = path;
    if (QFileInfo(targetPath).suffix().isEmpty()) {
        targetPath += QStringLiteral(".kaira");
    }
    return saveProjectToPath(targetPath);
}

bool MainWindow::saveProjectToPath(const QString &path)
{
    const auto result = kaira::shared::saveProject(m_project, path.toStdString());
    if (!result.ok) {
        KMessageBox::error(this,
                           i18n("Could not save project file:\n%1\n\n%2", path, QString::fromStdString(result.error)),
                           i18n("Failed to Save Project"));
        return false;
    }

    m_projectPath = QFileInfo(path).absoluteFilePath();
    m_hasProject = true;
    m_isDirty = false;
    m_recentProjectsAction->addUrl(QUrl::fromLocalFile(m_projectPath));
    updateActionStates();
    updateWindowTitle();
    return true;
}

void MainWindow::onCloseProject()
{
    m_project = {};
    m_projectPath.clear();
    m_hasProject = false;
    m_isDirty = false;
    updateActionStates();
    updateWindowTitle();
}

void MainWindow::onSceneModified()
{
    m_isDirty = true;
    updateWindowTitle();
}

void MainWindow::updateActionStates()
{
    if (m_saveAction != nullptr) {
        m_saveAction->setEnabled(m_hasProject);
    }
    if (m_saveAsAction != nullptr) {
        m_saveAsAction->setEnabled(m_hasProject);
    }
    if (m_closeProjectAction != nullptr) {
        m_closeProjectAction->setEnabled(m_hasProject);
    }
}

void MainWindow::updateWindowTitle()
{
    if (!m_hasProject) {
        setWindowTitle(i18n("Kaira"));
        setWindowModified(false);
        return;
    }

    const QString projectName = QString::fromStdString(m_project.name);
    setWindowTitle(i18n("%1 - Kaira[*]", projectName));
    setWindowModified(m_isDirty);
}
