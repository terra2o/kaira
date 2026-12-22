// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mainwindow.h"
#include "inspectorwidget.h"
#include "scenehierarchywidget.h"
#include "viewportwindow.h"

#include <kaira/shared/scene_serializer.hpp>

#include <KActionCollection>
#include <KLocalizedString>
#include <KStandardAction>

#include <QAction>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QListWidget>
#include <QMessageBox>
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
    updateWindowTitle();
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

    KStandardAction::openNew(this, &MainWindow::onNewScene, actions);
    KStandardAction::open(this, &MainWindow::onOpenScene, actions);
    KStandardAction::save(this, &MainWindow::onSaveScene, actions);
    KStandardAction::saveAs(this, &MainWindow::onSaveSceneAs, actions);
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

void MainWindow::onNewScene()
{
    m_scene.clear();
    m_currentScenePath.clear();
    m_isDirty = false;
    m_hierarchyWidget->rebuild();
    m_inspectorWidget->setEntity(kaira::shared::kInvalidEntityId);
    updateWindowTitle();
}

void MainWindow::onOpenScene()
{
    const QString path = QFileDialog::getOpenFileName(this,
                                                      i18n("Open Scene"),
                                                      QString(),
                                                      i18n("Kaira Scene (*.kscene);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    kaira::shared::Scene loaded;
    const auto result = kaira::shared::loadScene(path.toStdString(), loaded);
    if (!result.ok) {
        QMessageBox::warning(this,
                             i18n("Failed to Open Scene"),
                             QString::fromStdString(result.error));
        return;
    }

    m_scene = std::move(loaded);
    m_currentScenePath = path;
    m_isDirty = false;
    m_hierarchyWidget->rebuild();
    m_inspectorWidget->setEntity(kaira::shared::kInvalidEntityId);
    updateWindowTitle();
}

bool MainWindow::onSaveScene()
{
    if (m_currentScenePath.isEmpty()) {
        return onSaveSceneAs();
    }
    return saveSceneToPath(m_currentScenePath);
}

bool MainWindow::onSaveSceneAs()
{
    const QString path = QFileDialog::getSaveFileName(this,
                                                      i18n("Save Scene As"),
                                                      m_currentScenePath,
                                                      i18n("Kaira Scene (*.kscene);;All Files (*)"));
    if (path.isEmpty()) {
        return false;
    }

    QString targetPath = path;
    if (QFileInfo(targetPath).suffix().isEmpty()) {
        targetPath += QStringLiteral(".kscene");
    }
    return saveSceneToPath(targetPath);
}

bool MainWindow::saveSceneToPath(const QString &path)
{
    const auto result = kaira::shared::saveScene(m_scene, path.toStdString());
    if (!result.ok) {
        QMessageBox::warning(this,
                             i18n("Failed to Save Scene"),
                             QString::fromStdString(result.error));
        return false;
    }

    m_currentScenePath = path;
    m_isDirty = false;
    updateWindowTitle();
    return true;
}

void MainWindow::onSceneModified()
{
    m_isDirty = true;
    updateWindowTitle();
}

void MainWindow::updateWindowTitle()
{
    const QString sceneLabel = m_currentScenePath.isEmpty() ? QString::fromStdString(m_scene.name)
                                                            : QFileInfo(m_currentScenePath).fileName();
    setWindowTitle(i18n("Kaira - %1[*]", sceneLabel));
    setWindowModified(m_isDirty);
}
