// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mainwindow.h"

#include <KActionCollection>
#include <KLocalizedString>
#include <KStandardAction>

#include <QAction>
#include <QDockWidget>
#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget *parent)
    : KXmlGuiWindow(parent)
{
    setWindowTitle(i18n("Kaira"));
    resize(1280, 720);

    setupViewport();
    setupDocks();
    setupActions();

    setupGUI(Default, QStringLiteral("kairaeditorui.rc"));
    setAutoSaveSettings();
}

void MainWindow::setupViewport()
{
    auto *container = new QFrame(this);
    container->setObjectName(QStringLiteral("ViewportPlaceholder"));
    container->setFrameShape(QFrame::StyledPanel);
    container->setFrameShadow(QFrame::Sunken);

    auto *layout = new QVBoxLayout(container);
    layout->setAlignment(Qt::AlignCenter);

    auto *label = new QLabel(i18n("Viewport"), container);
    label->setAlignment(Qt::AlignCenter);
    label->setEnabled(false);

    layout->addWidget(label);
    setCentralWidget(container);
}

void MainWindow::setupDocks()
{
    // object names are required for dock state persistence via KConfig
    m_sceneHierarchyDock = new QDockWidget(i18n("Scene Hierarchy"), this);
    m_sceneHierarchyDock->setObjectName(QStringLiteral("SceneHierarchyDock"));
    auto *hierarchyTree = new QTreeWidget(m_sceneHierarchyDock);
    hierarchyTree->setHeaderHidden(true);
    auto *rootItem = new QTreeWidgetItem(hierarchyTree, {i18n("Untitled Scene")});
    rootItem->setIcon(0, QIcon::fromTheme(QStringLiteral("folder")));
    hierarchyTree->expandAll();
    m_sceneHierarchyDock->setWidget(hierarchyTree);
    addDockWidget(Qt::LeftDockWidgetArea, m_sceneHierarchyDock);

    m_inspectorDock = new QDockWidget(i18n("Inspector"), this);
    m_inspectorDock->setObjectName(QStringLiteral("InspectorDock"));
    auto *inspectorLabel = new QLabel(i18n("No object selected"), m_inspectorDock);
    inspectorLabel->setAlignment(Qt::AlignCenter);
    inspectorLabel->setEnabled(false);
    m_inspectorDock->setWidget(inspectorLabel);
    addDockWidget(Qt::RightDockWidgetArea, m_inspectorDock);

    m_assetBrowserDock = new QDockWidget(i18n("Asset Browser"), this);
    m_assetBrowserDock->setObjectName(QStringLiteral("AssetBrowserDock"));
    auto *assetList = new QListWidget(m_assetBrowserDock);
    assetList->setViewMode(QListView::IconMode);
    assetList->setResizeMode(QListView::Adjust);
    m_assetBrowserDock->setWidget(assetList);
    addDockWidget(Qt::LeftDockWidgetArea, m_assetBrowserDock);

    splitDockWidget(m_sceneHierarchyDock, m_assetBrowserDock, Qt::Vertical);
}

void MainWindow::setupActions()
{
    KActionCollection *actions = actionCollection();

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
