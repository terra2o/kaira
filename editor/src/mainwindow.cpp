// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mainwindow.h"
#include "animationtimelinewidget.h"
#include "cppprojecttemplate.h"
#include "exportdialog.h"
#include "filesystemwidget.h"
#include "inspectorwidget.h"
#include "jobmanager.h"
#include "kairaeditorsettings.h"
#include "notifications.h"
#include "outputlogwidget.h"
#include "projectbuilder.h"
#include "projectexporter.h"
#include "scenehierarchywidget.h"
#include "scripteditorwidget.h"
#include "settingsdialog.h"
#include "toolrunner.h"
#include "uiworkspacewidget.h"
#include "updatechecker.h"
#include "updateinstaller.h"
#include "viewportwindow.h"

#include <kaira/shared/project_serializer.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KActionCollection>
#include <KActionMenu>
#include <KColorSchemeManager>
#include <KColorSchemeMenu>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KRecentFilesAction>
#include <KSharedConfig>
#include <KStandardAction>
#include <kcolorscheme_version.h>

#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <memory>

namespace
{
constexpr const char *kDefaultSceneRelativePath = "main.kscene";
}

MainWindow::MainWindow(QWidget *parent)
    : KXmlGuiWindow(parent)
{
    resize(1280, 720);

    m_jobManager = new JobManager(this);

    m_undoGroup = new QUndoGroup(this);
    m_undoStack = createSceneUndoStack();
    m_sceneTabs.append({{}, {}, m_undoStack, false});
    m_activeSceneTab = 0;
    m_undoGroup->setActiveStack(m_undoStack);

    setupViewport();
    setupDocks();
    setupActions();

    m_projectBuilder = new ProjectBuilder(m_outputWidget, this);
    connect(m_projectBuilder, &ProjectBuilder::buildStarted, this, [this]() {
        updateActionStates();
    });
    connect(m_projectBuilder, &ProjectBuilder::buildFinished, this, [this](bool success, const QString &executablePath, const QString &) {
        const bool shouldLaunch = m_launchAfterBuild;
        m_launchAfterBuild = false;
        updateActionStates();
        if (shouldLaunch && success && !executablePath.isEmpty()) {
            launchExecutable(executablePath, true);
        }
    });

    connect(m_jobManager, &JobManager::jobStarted, this, [this](const QString &label) {
        if (m_outputWidget != nullptr) {
            m_outputWidget->appendMessage(i18n("Started: %1", label), OutputLogWidget::LogLevel::Info);
        }
    });
    connect(m_jobManager, &JobManager::jobFinished, this, [this](const QString &label) {
        if (m_outputWidget != nullptr) {
            m_outputWidget->appendMessage(i18n("Finished: %1", label), OutputLogWidget::LogLevel::Info);
        }
    });
    connect(m_jobManager, &JobManager::jobFailed, this, [this](const QString &label, const QString &error) {
        if (m_outputWidget != nullptr) {
            m_outputWidget->appendMessage(i18n("Failed: %1 (%2)", label, error), OutputLogWidget::LogLevel::Error);
        }
    });

    setupGUI(Default, QStringLiteral("kairaeditorui.rc"));
    if (auto *donateAction = actionCollection()->action(QStringLiteral("help_donate"))) {
        donateAction->disconnect();
        connect(donateAction, &QAction::triggered, this, []() {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://buymeacoffee.com/terra2o")));
        });
    }
    setAutoSaveSettings();
    m_autoSaveTimer = new QTimer(this);
    connect(m_autoSaveTimer, &QTimer::timeout, this, [this]() {
        if (!m_hasProject) {
            return;
        }
        onSaveAll();
    });
    applySettings();
    setupUpdater();
    updateActionStates();
    updateWindowTitle();
}

MainWindow::~MainWindow()
{
    if (m_jobManager != nullptr) {
        m_jobManager->shutdown();
    }
    if (m_projectBuilder != nullptr) {
        m_projectBuilder->cancel();
    }
    if (m_runnerProcess != nullptr && m_runnerProcess->state() != QProcess::NotRunning) {
        m_runnerProcess->terminate();
        if (!m_runnerProcess->waitForFinished(2000)) {
            m_runnerProcess->kill();
            m_runnerProcess->waitForFinished(1000);
        }
    }
    if (m_recentProjectsAction != nullptr) {
        m_recentProjectsAction->saveEntries(KSharedConfig::openConfig()->group(QStringLiteral("RecentProjects")));
    }
}

bool MainWindow::queryClose()
{
    return maybeSaveChanges();
}

void MainWindow::setupViewport()
{
    auto *workspaceRoot = new QWidget(this);
    workspaceRoot->setObjectName(QStringLiteral("CentralWorkspace"));
    auto *workspaceLayout = new QVBoxLayout(workspaceRoot);
    workspaceLayout->setContentsMargins(0, 0, 0, 0);
    workspaceLayout->setSpacing(0);

    m_workspaceActionGroup = new QActionGroup(this);
    m_workspaceActionGroup->setExclusive(true);

    m_view2DAction = new QAction(QIcon::fromTheme(QStringLiteral("view-preview")), i18n("2D"), this);
    m_view2DAction->setCheckable(true);
    m_view2DAction->setChecked(true);
    m_view2DAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    connect(m_view2DAction, &QAction::triggered, this, &MainWindow::onSwitchToViewport);
    m_workspaceActionGroup->addAction(m_view2DAction);

    m_viewScriptAction = new QAction(QIcon::fromTheme(QStringLiteral("document-edit")), i18n("Script"), this);
    m_viewScriptAction->setCheckable(true);
    m_viewScriptAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    connect(m_viewScriptAction, &QAction::triggered, this, &MainWindow::onSwitchToScriptEditor);
    m_workspaceActionGroup->addAction(m_viewScriptAction);

    m_viewUiAction = new QAction(QIcon::fromTheme(QStringLiteral("view-form")), i18n("UI"), this);
    m_viewUiAction->setCheckable(true);
    m_viewUiAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));
    connect(m_viewUiAction, &QAction::triggered, this, &MainWindow::onSwitchToUiWorkspace);
    m_workspaceActionGroup->addAction(m_viewUiAction);

    setupWorkspaceSwitcher(workspaceLayout);

    m_updateBanner = new KMessageWidget(workspaceRoot);
    m_updateBanner->setMessageType(KMessageWidget::Information);
    m_updateBanner->setCloseButtonVisible(true);
    m_updateBanner->setWordWrap(true);
    m_updateBanner->hide();
    workspaceLayout->addWidget(m_updateBanner);

    m_centerStack = new QStackedWidget(workspaceRoot);
    m_centerStack->setObjectName(QStringLiteral("CenterWorkspaceStack"));

    m_viewportWindow = new ViewportWindow();
    m_viewportWindow->setScene(&m_scene);
    m_viewportWindow->setUndoStack(m_undoStack);
    // wrap the native window container in a plain widget with margins so docking to empty sides works
    auto *wrapper = new QWidget(m_centerStack);
    wrapper->setObjectName(QStringLiteral("ViewportWrapper"));
    auto *layout = new QVBoxLayout(wrapper);
    layout->setContentsMargins(4, 2, 4, 4);
    layout->setSpacing(2);
    setupSceneTabs(layout);
    setupViewportToolbar(layout);
    auto *container = QWidget::createWindowContainer(m_viewportWindow, wrapper);
    container->setObjectName(QStringLiteral("ViewportContainer"));
    container->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(container, 1);
    m_centerStack->addWidget(wrapper);

    m_scriptEditor = new ScriptEditorWidget(m_centerStack);
    m_scriptEditor->setObjectName(QStringLiteral("ScriptEditorWidget"));
    m_centerStack->addWidget(m_scriptEditor);

    m_uiWorkspace = new UiWorkspaceWidget(m_centerStack);
    m_uiWorkspace->setObjectName(QStringLiteral("UiWorkspaceWidget"));
    m_centerStack->addWidget(m_uiWorkspace);

    connect(m_uiWorkspace, &UiWorkspaceWidget::editSourceRequested, this, &MainWindow::onOpenFileInScriptEditor);
    connect(m_uiWorkspace, &UiWorkspaceWidget::previewError, this, [this](const QString &message) {
        if (m_outputWidget != nullptr) {
            m_outputWidget->appendMessage(message, OutputLogWidget::LogLevel::Error);
        }
    });
    connect(m_scriptEditor, &ScriptEditorWidget::fileSaved, m_uiWorkspace, &UiWorkspaceWidget::reloadIfWatching);
    connect(m_scriptEditor, &ScriptEditorWidget::fileSaved, this, [this](const QString &path) {
        if (m_fileSystemWidget == nullptr) {
            return;
        }
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix == QStringLiteral("frag") || suffix == QStringLiteral("glsl")) {
            m_fileSystemWidget->compileShader(path, false);
        }
    });
    connect(m_scriptEditor, &ScriptEditorWidget::modifiedStateChanged, this, [this](bool) {
        updateActionStates();
        updateWindowTitle();
    });
    connect(m_scriptEditor, &ScriptEditorWidget::currentFileChanged, this, [this](const QString &) {
        updateActionStates();
    });

    workspaceLayout->addWidget(m_centerStack, 1);
    setCentralWidget(workspaceRoot);
}

void MainWindow::setupSceneTabs(QVBoxLayout *parentLayout)
{
    auto *row = new QWidget(this);
    auto *rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(2);

    m_sceneTabBar = new QTabBar(row);
    m_sceneTabBar->setDocumentMode(true);
    m_sceneTabBar->setTabsClosable(true);
    m_sceneTabBar->setMovable(true);
    m_sceneTabBar->setExpanding(false);
    m_sceneTabBar->setElideMode(Qt::ElideMiddle);
    connect(m_sceneTabBar, &QTabBar::currentChanged, this, &MainWindow::onSceneTabChanged);
    connect(m_sceneTabBar, &QTabBar::tabCloseRequested, this, &MainWindow::onSceneTabCloseRequested);
    connect(m_sceneTabBar, &QTabBar::tabMoved, this, &MainWindow::onSceneTabMoved);
    rowLayout->addWidget(m_sceneTabBar, 1);

    auto *addTabButton = new QToolButton(row);
    addTabButton->setIcon(QIcon::fromTheme(QStringLiteral("tab-new")));
    addTabButton->setToolTip(i18n("New Scene Tab"));
    addTabButton->setAutoRaise(true);
    connect(addTabButton, &QToolButton::clicked, this, &MainWindow::onNewScene);
    rowLayout->addWidget(addTabButton);

    parentLayout->addWidget(row);
    updateSceneTabBar();
}

QUndoStack *MainWindow::createSceneUndoStack()
{
    auto *stack = new QUndoStack(this);
    if (m_undoGroup != nullptr) {
        m_undoGroup->addStack(stack);
    }
    connect(stack, &QUndoStack::cleanChanged, this, [this, stack](bool clean) {
        for (int i = 0; i < m_sceneTabs.size(); ++i) {
            if (m_sceneTabs[i].undoStack != stack) {
                continue;
            }
            m_sceneTabs[i].isDirty = !clean;
            if (i == m_activeSceneTab) {
                m_isDirty = !clean;
            }
            break;
        }
        updateSceneTabBar();
        updateWindowTitle();
    });
    return stack;
}

void MainWindow::bindActiveUndoStack(QUndoStack *stack)
{
    m_undoStack = stack;
    if (m_undoGroup != nullptr) {
        m_undoGroup->setActiveStack(stack);
    }
    if (m_viewportWindow != nullptr) {
        m_viewportWindow->setUndoStack(stack);
    }
    if (m_hierarchyWidget != nullptr) {
        m_hierarchyWidget->setUndoStack(stack);
    }
    if (m_inspectorWidget != nullptr) {
        m_inspectorWidget->setUndoStack(stack);
    }
    if (m_animationWidget != nullptr) {
        m_animationWidget->setUndoStack(stack);
    }
}

void MainWindow::syncActiveSceneTab()
{
    if (m_activeSceneTab < 0 || m_activeSceneTab >= m_sceneTabs.size()) {
        return;
    }
    m_sceneTabs[m_activeSceneTab].scene = m_scene;
    m_sceneTabs[m_activeSceneTab].path = m_scenePath;
    m_sceneTabs[m_activeSceneTab].isDirty = m_isDirty;
}

void MainWindow::switchToSceneTab(int index)
{
    if (index < 0 || index >= m_sceneTabs.size() || index == m_activeSceneTab) {
        return;
    }
    commitFocusedInput();
    syncActiveSceneTab();
    m_activeSceneTab = index;
    m_scene = m_sceneTabs[index].scene;
    m_scenePath = m_sceneTabs[index].path;
    m_isDirty = m_sceneTabs[index].isDirty;
    bindActiveUndoStack(m_sceneTabs[index].undoStack);
    resetSceneView();
    updateSceneTabBar();
    updateWindowTitle();
}

QString MainWindow::sceneTabTitle(const OpenSceneTab &tab) const
{
    QString title;
    if (!tab.path.isEmpty()) {
        title = QFileInfo(tab.path).completeBaseName();
    } else if (!tab.scene.name.empty()) {
        title = QString::fromStdString(tab.scene.name);
    } else {
        title = i18n("Untitled Scene");
    }
    if (tab.isDirty) {
        title += QStringLiteral(" *");
    }
    return title;
}

void MainWindow::updateSceneTabBar()
{
    if (m_sceneTabBar == nullptr) {
        return;
    }
    if (m_activeSceneTab >= 0 && m_activeSceneTab < m_sceneTabs.size()) {
        m_sceneTabs[m_activeSceneTab].path = m_scenePath;
        m_sceneTabs[m_activeSceneTab].isDirty = m_isDirty;
        if (m_sceneTabs[m_activeSceneTab].path.isEmpty()) {
            m_sceneTabs[m_activeSceneTab].scene.name = m_scene.name;
        }
    }

    m_updatingSceneTabs = true;
    while (m_sceneTabBar->count() > m_sceneTabs.size()) {
        m_sceneTabBar->removeTab(m_sceneTabBar->count() - 1);
    }
    while (m_sceneTabBar->count() < m_sceneTabs.size()) {
        m_sceneTabBar->addTab(QString());
    }
    for (int i = 0; i < m_sceneTabs.size(); ++i) {
        m_sceneTabBar->setTabText(i, sceneTabTitle(m_sceneTabs[i]));
        m_sceneTabBar->setTabToolTip(i, m_sceneTabs[i].path.isEmpty() ? i18n("Unsaved scene") : m_sceneTabs[i].path);
    }
    if (m_activeSceneTab >= 0 && m_activeSceneTab < m_sceneTabBar->count()) {
        m_sceneTabBar->setCurrentIndex(m_activeSceneTab);
    }
    m_sceneTabBar->setVisible(m_hasProject || m_sceneTabs.size() > 1 || !m_scenePath.isEmpty());
    m_updatingSceneTabs = false;
}

int MainWindow::findSceneTabByPath(const QString &absolutePath) const
{
    const QString target = QFileInfo(absolutePath).absoluteFilePath();
    for (int i = 0; i < m_sceneTabs.size(); ++i) {
        const QString &tabPath = (i == m_activeSceneTab) ? m_scenePath : m_sceneTabs[i].path;
        if (!tabPath.isEmpty() && QFileInfo(tabPath).absoluteFilePath() == target) {
            return i;
        }
    }
    return -1;
}

bool MainWindow::hasAnyDirtySceneTab() const
{
    for (int i = 0; i < m_sceneTabs.size(); ++i) {
        const bool dirty = (i == m_activeSceneTab) ? m_isDirty : m_sceneTabs[i].isDirty;
        if (dirty) {
            return true;
        }
    }
    return false;
}

void MainWindow::resetSceneTabsToSingle(kaira::shared::Scene scene, const QString &path, bool dirty)
{
    for (auto &tab : m_sceneTabs) {
        if (tab.undoStack != nullptr) {
            if (m_undoGroup != nullptr) {
                m_undoGroup->removeStack(tab.undoStack);
            }
            delete tab.undoStack;
        }
    }
    m_sceneTabs.clear();
    QUndoStack *stack = createSceneUndoStack();
    m_scene = std::move(scene);
    m_scenePath = path;
    m_isDirty = dirty;
    m_sceneTabs.append({m_scene, m_scenePath, stack, m_isDirty});
    m_activeSceneTab = 0;
    bindActiveUndoStack(stack);
    updateSceneTabBar();
}

void MainWindow::onSceneTabChanged(int index)
{
    if (m_updatingSceneTabs) {
        return;
    }
    switchToSceneTab(index);
}

void MainWindow::onSceneTabMoved(int from, int to)
{
    if (m_updatingSceneTabs || from < 0 || to < 0 || from >= m_sceneTabs.size() || to >= m_sceneTabs.size() || from == to) {
        return;
    }
    m_sceneTabs.move(from, to);
    m_activeSceneTab = m_sceneTabBar->currentIndex();
}

void MainWindow::onSceneTabCloseRequested(int index)
{
    if (index < 0 || index >= m_sceneTabs.size()) {
        return;
    }

    if (index != m_activeSceneTab) {
        switchToSceneTab(index);
    }

    if (m_isDirty) {
        const QString name = sceneTabTitle(m_sceneTabs[index]).remove(QStringLiteral(" *"));
        const auto reply = KMessageBox::warningTwoActionsCancel(this,
                                                                i18n("Scene '%1' has unsaved changes. Save before closing?", name),
                                                                i18n("Unsaved Changes"),
                                                                KStandardGuiItem::save(),
                                                                KStandardGuiItem::discard());
        if (reply == KMessageBox::Cancel) {
            return;
        }
        if (reply == KMessageBox::PrimaryAction && !onSaveScene()) {
            return;
        }
    }

    if (m_sceneTabs.size() <= 1) {
        resetSceneTabsToSingle({}, {}, false);
        resetSceneView();
        updateWindowTitle();
        return;
    }

    QUndoStack *removedStack = m_sceneTabs[index].undoStack;
    m_sceneTabs.removeAt(index);
    if (removedStack != nullptr) {
        if (m_undoGroup != nullptr) {
            m_undoGroup->removeStack(removedStack);
        }
        delete removedStack;
    }

    const int nextIndex = std::min(index, static_cast<int>(m_sceneTabs.size()) - 1);
    m_activeSceneTab = nextIndex;
    m_scene = m_sceneTabs[nextIndex].scene;
    m_scenePath = m_sceneTabs[nextIndex].path;
    m_isDirty = m_sceneTabs[nextIndex].isDirty;
    bindActiveUndoStack(m_sceneTabs[nextIndex].undoStack);
    resetSceneView();
    updateSceneTabBar();
    updateWindowTitle();
}

bool MainWindow::openSceneInTab(const QString &path)
{
    const QString absPath = QFileInfo(path).absoluteFilePath();
    const int existingIndex = findSceneTabByPath(absPath);
    if (existingIndex >= 0) {
        switchToSceneTab(existingIndex);
        onSwitchToViewport();
        return true;
    }

    kaira::shared::Scene loaded;
    QString resolvedPath;
    if (!loadSceneInto(absPath, loaded, resolvedPath)) {
        return false;
    }

    const bool replaceEmptyTab = (m_sceneTabs.size() == 1 && m_scenePath.isEmpty() && !m_isDirty && m_scene.entities.empty() && m_scene.name.empty());
    if (replaceEmptyTab) {
        resetSceneTabsToSingle(std::move(loaded), resolvedPath, false);
        resetSceneView();
        onSwitchToViewport();
        updateWindowTitle();
        return true;
    }

    syncActiveSceneTab();
    QUndoStack *stack = createSceneUndoStack();
    m_sceneTabs.append({loaded, resolvedPath, stack, false});
    const int newIndex = static_cast<int>(m_sceneTabs.size()) - 1;
    m_activeSceneTab = newIndex;
    m_scene = std::move(loaded);
    m_scenePath = resolvedPath;
    m_isDirty = false;
    bindActiveUndoStack(stack);
    resetSceneView();
    updateSceneTabBar();
    onSwitchToViewport();
    updateWindowTitle();
    return true;
}

void MainWindow::setupViewportToolbar(QVBoxLayout *parentLayout)
{
    KActionCollection *actions = actionCollection();
    m_viewportToolGroup = new QActionGroup(this);
    m_viewportToolGroup->setExclusive(true);

    auto addToolAction = [this,
                          actions](const QString &actionName, const QString &iconName, const QString &label, const QKeySequence &shortcut, ViewportTool tool) {
        auto *action = new QAction(QIcon::fromTheme(iconName), label, this);
        action->setCheckable(true);
        action->setShortcut(shortcut);
        action->setShortcutContext(Qt::WindowShortcut);
        action->setToolTip(i18nc("@info:tooltip", "%1 (%2)", label, shortcut.toString(QKeySequence::NativeText)));
        connect(action, &QAction::triggered, this, [this, tool]() {
            if (m_viewportWindow) {
                m_viewportWindow->setActiveTool(tool);
            }
        });
        m_viewportToolGroup->addAction(action);
        actions->addAction(actionName, action);
        return action;
    };

    m_toolSelectAction =
        addToolAction(QStringLiteral("viewport_tool_select"), QStringLiteral("edit-select"), i18n("Select"), QKeySequence(Qt::Key_Q), ViewportTool::Select);
    m_toolMoveAction =
        addToolAction(QStringLiteral("viewport_tool_move"), QStringLiteral("transform-move"), i18n("Move"), QKeySequence(Qt::Key_W), ViewportTool::Move);
    m_toolRotateAction = addToolAction(QStringLiteral("viewport_tool_rotate"),
                                       QStringLiteral("transform-rotate"),
                                       i18n("Rotate"),
                                       QKeySequence(Qt::Key_E),
                                       ViewportTool::Rotate);
    m_toolScaleAction =
        addToolAction(QStringLiteral("viewport_tool_scale"), QStringLiteral("transform-scale"), i18n("Scale"), QKeySequence(Qt::Key_R), ViewportTool::Scale);
    m_toolSelectAction->setChecked(true);

    auto *bar = new QWidget(this);
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(0, 0, 0, 0);
    barLayout->setSpacing(2);

    auto addToolButton = [bar, barLayout](QAction *action) {
        auto *button = new QToolButton(bar);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setAutoRaise(true);
        barLayout->addWidget(button);
    };

    addToolButton(m_toolSelectAction);
    addToolButton(m_toolMoveAction);
    addToolButton(m_toolRotateAction);
    addToolButton(m_toolScaleAction);

    auto *previewLightingAction = new QAction(QIcon::fromTheme(QStringLiteral("lightbulb")), i18n("Preview Lighting"), this);
    previewLightingAction->setCheckable(true);
    previewLightingAction->setChecked(true);
    previewLightingAction->setToolTip(i18n("Toggle 2D lighting preview in the editor viewport without changing the scene file"));
    connect(previewLightingAction, &QAction::toggled, this, [this](bool checked) {
        if (m_viewportWindow != nullptr) {
            m_viewportWindow->setLightingPreviewEnabled(checked);
        }
    });
    actions->addAction(QStringLiteral("viewport_preview_lighting"), previewLightingAction);
    auto *lightingBtn = new QToolButton(bar);
    lightingBtn->setDefaultAction(previewLightingAction);
    lightingBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    lightingBtn->setAutoRaise(true);
    barLayout->addSpacing(8);
    barLayout->addWidget(lightingBtn);

    barLayout->addStretch();

    parentLayout->addWidget(bar);
}

void MainWindow::setupWorkspaceSwitcher(QVBoxLayout *parentLayout)
{
    auto *bar = new QWidget(this);
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(4, 2, 4, 2);
    barLayout->setSpacing(4);
    barLayout->addStretch();

    auto *button2D = new QToolButton(bar);
    button2D->setDefaultAction(m_view2DAction);
    button2D->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button2D->setAutoRaise(true);
    barLayout->addWidget(button2D);

    auto *buttonScript = new QToolButton(bar);
    buttonScript->setDefaultAction(m_viewScriptAction);
    buttonScript->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    buttonScript->setAutoRaise(true);
    barLayout->addWidget(buttonScript);

    auto *buttonUi = new QToolButton(bar);
    buttonUi->setDefaultAction(m_viewUiAction);
    buttonUi->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    buttonUi->setAutoRaise(true);
    barLayout->addWidget(buttonUi);

    barLayout->addStretch();
    parentLayout->addWidget(bar);
}

void MainWindow::setupDocks()
{
    setDockNestingEnabled(true);

    // object names are required for dock state persistence via KConfig
    m_sceneHierarchyDock = new QDockWidget(i18n("Scene Hierarchy"), this);
    m_sceneHierarchyDock->setObjectName(QStringLiteral("SceneHierarchyDock"));
    m_sceneHierarchyDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_hierarchyWidget = new SceneHierarchyWidget(&m_scene, m_undoStack, m_sceneHierarchyDock);
    m_sceneHierarchyDock->setWidget(m_hierarchyWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_sceneHierarchyDock);

    m_inspectorDock = new QDockWidget(i18n("Inspector"), this);
    m_inspectorDock->setObjectName(QStringLiteral("InspectorDock"));
    m_inspectorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_inspectorWidget = new InspectorWidget(&m_scene, m_undoStack, m_inspectorDock);
    m_inspectorDock->setWidget(m_inspectorWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_inspectorDock);

    m_assetBrowserDock = new QDockWidget(i18n("FileSystem"), this);
    m_assetBrowserDock->setObjectName(QStringLiteral("AssetBrowserDock"));
    m_assetBrowserDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_fileSystemWidget = new FileSystemWidget(m_assetBrowserDock);
    m_assetBrowserDock->setWidget(m_fileSystemWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_assetBrowserDock);

    m_outputDock = new QDockWidget(i18n("Output"), this);
    m_outputDock->setObjectName(QStringLiteral("OutputLogDock"));
    m_outputDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_outputWidget = new OutputLogWidget(m_outputDock);
    m_outputDock->setWidget(m_outputWidget);
    addDockWidget(Qt::BottomDockWidgetArea, m_outputDock);

    m_animationDock = new QDockWidget(i18n("Animation Timeline"), this);
    m_animationDock->setObjectName(QStringLiteral("AnimationTimelineDock"));
    m_animationDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_animationWidget = new AnimationTimelineWidget(&m_scene, m_undoStack, m_animationDock);
    m_animationDock->setWidget(m_animationWidget);
    addDockWidget(Qt::BottomDockWidgetArea, m_animationDock);
    tabifyDockWidget(m_outputDock, m_animationDock);
    m_outputDock->raise();

    splitDockWidget(m_sceneHierarchyDock, m_assetBrowserDock, Qt::Vertical);

    connect(m_hierarchyWidget, &SceneHierarchyWidget::entitiesSelected, m_inspectorWidget, &InspectorWidget::setEntities);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::entitiesSelected, m_animationWidget, [this](const std::vector<kaira::shared::EntityId> &ids) {
        m_animationWidget->setEntity(ids.size() == 1 ? ids.front() : kaira::shared::kInvalidEntityId);
    });
    connect(m_hierarchyWidget, &SceneHierarchyWidget::sceneSelected, m_inspectorWidget, &InspectorWidget::setSceneSelected);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::sceneSelected, m_animationWidget, [this]() {
        m_animationWidget->setEntity(kaira::shared::kInvalidEntityId);
    });
    connect(m_hierarchyWidget, &SceneHierarchyWidget::entityChanged, m_inspectorWidget, &InspectorWidget::refreshEntity);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::entitiesChanged, m_inspectorWidget, &InspectorWidget::refreshEntities);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::entityChanged, m_animationWidget, &AnimationTimelineWidget::refreshEntity);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::entitiesChanged, m_animationWidget, [this](const std::vector<kaira::shared::EntityId> &ids) {
        if (ids.size() == 1) {
            m_animationWidget->refreshEntity(ids.front());
        }
    });
    connect(m_hierarchyWidget, &SceneHierarchyWidget::sceneModified, this, &MainWindow::onSceneModified);
    connect(m_inspectorWidget, &InspectorWidget::entityRenamed, m_hierarchyWidget, &SceneHierarchyWidget::refreshEntityName);
    connect(m_inspectorWidget, &InspectorWidget::sceneRenamed, m_hierarchyWidget, &SceneHierarchyWidget::refreshSceneName);
    connect(m_inspectorWidget, &InspectorWidget::sceneModified, this, &MainWindow::onSceneModified);
    connect(m_inspectorWidget, &InspectorWidget::openAnimationTimelineRequested, this, [this](const QString &clipName) {
        m_animationDock->show();
        m_animationDock->raise();
        if (!clipName.isEmpty()) {
            m_animationWidget->focusClip(clipName);
        }
    });
    connect(m_animationWidget, &AnimationTimelineWidget::sceneModified, this, [this]() {
        m_inspectorWidget->refresh();
        onSceneModified();
    });
    if (m_viewportWindow != nullptr) {
        connect(m_animationWidget, &AnimationTimelineWidget::previewChanged, m_viewportWindow, &ViewportWindow::setPropertyAnimationPreview);
        connect(m_animationWidget, &AnimationTimelineWidget::previewCleared, m_viewportWindow, &ViewportWindow::clearPropertyAnimationPreview);
        connect(m_inspectorWidget, &InspectorWidget::particlePreviewChanged, m_viewportWindow, &ViewportWindow::setParticlePreviewActive);
        connect(m_inspectorWidget, &InspectorWidget::particlePreviewRestartRequested, m_viewportWindow, &ViewportWindow::restartParticlePreview);
        connect(m_inspectorWidget, &InspectorWidget::particlePreviewBurstRequested, m_viewportWindow, &ViewportWindow::burstParticlePreview);
        connect(m_inspectorWidget, &InspectorWidget::particlePreviewCleared, m_viewportWindow, &ViewportWindow::clearParticlePreview);
    }
    connect(m_inspectorWidget, &InspectorWidget::addChildColliderRequested, m_hierarchyWidget, &SceneHierarchyWidget::addChildCollider);
    connect(m_inspectorWidget, &InspectorWidget::openScriptRequested, this, [this](const QString &scriptPath) {
        const QString resolved = QFileInfo(scriptPath).isAbsolute() ? scriptPath : QDir(projectDir()).filePath(scriptPath);
        onOpenFileInScriptEditor(resolved);
    });
    connect(m_inspectorWidget, &InspectorWidget::openSceneRequested, this, [this](const QString &scenePath) {
        const QString resolved = QFileInfo(scenePath).isAbsolute() ? scenePath : QDir(projectDir()).filePath(scenePath);
        openSceneInTab(resolved);
    });

    m_viewportWindow->setScriptLogCallback([this](kaira::runtime::ScriptLogLevel level, const std::string &message) {
        const QString qmsg = QString::fromStdString(message);
        const auto logLevel = (level == kaira::runtime::ScriptLogLevel::Error) ? OutputLogWidget::LogLevel::Error : OutputLogWidget::LogLevel::Info;
        QMetaObject::invokeMethod(this, [this, qmsg, logLevel]() {
            if (!m_outputWidget) {
                return;
            }
            m_outputWidget->appendMessage(qmsg, logLevel);
        });
    });
    connect(m_fileSystemWidget, &FileSystemWidget::sceneOpenRequested, this, &MainWindow::onOpenSceneFromBrowser);
    connect(m_fileSystemWidget, &FileSystemWidget::fileOpenRequested, this, &MainWindow::onOpenFileInScriptEditor);
    connect(m_fileSystemWidget, &FileSystemWidget::uiDocumentPreviewRequested, this, &MainWindow::onPreviewUiDocument);
    connect(m_fileSystemWidget, &FileSystemWidget::fontPreviewRequested, this, &MainWindow::onPreviewFont);
    connect(m_fileSystemWidget, &FileSystemWidget::shaderCompileOutput, this, [this](const QString &message, bool isError) {
        if (!m_outputWidget) {
            return;
        }
        m_outputWidget->appendMessage(message, isError ? OutputLogWidget::LogLevel::Error : OutputLogWidget::LogLevel::Info);
    });
    connect(m_fileSystemWidget, &FileSystemWidget::shaderCompiled, m_viewportWindow, &ViewportWindow::reloadShader);
    connect(m_viewportWindow, &ViewportWindow::entitiesSelected, m_hierarchyWidget, &SceneHierarchyWidget::selectEntities);
    connect(m_viewportWindow, &ViewportWindow::entitiesTransformChanged, m_inspectorWidget, &InspectorWidget::refreshEntities);
    connect(m_viewportWindow, &ViewportWindow::sceneModified, this, &MainWindow::onSceneModified);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::entitiesSelected, m_viewportWindow, &ViewportWindow::setSelectedEntities);
    connect(m_hierarchyWidget, &SceneHierarchyWidget::sceneSelected, this, [this]() {
        if (m_viewportWindow) {
            m_viewportWindow->setSelectedEntities({});
        }
    });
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
    m_saveAction->setToolTip(i18n("Save the active scene or script tab (Ctrl+S)"));

    m_saveAllAction = new QAction(QIcon::fromTheme(QStringLiteral("document-save-all")), i18n("Save All"), this);
    m_saveAllAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    m_saveAllAction->setToolTip(i18n("Save all modified scripts, open scenes, and project settings (Ctrl+Shift+S)"));
    connect(m_saveAllAction, &QAction::triggered, this, &MainWindow::onSaveAll);
    actions->addAction(QStringLiteral("file_save_all"), m_saveAllAction);

    m_saveAsAction = KStandardAction::saveAs(this, &MainWindow::onSaveProjectAs, actions);
    // saveAs defaults to Ctrl+Shift+S, which Save All uses
    actions->setDefaultShortcuts(m_saveAsAction, {});

    m_buildProjectAction = new QAction(QIcon::fromTheme(QStringLiteral("run-build")), i18n("Build Project"), this);
    m_buildProjectAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B));
    connect(m_buildProjectAction, &QAction::triggered, this, &MainWindow::onBuildProject);
    actions->addAction(QStringLiteral("project_build_cpp"), m_buildProjectAction);

    m_exportProjectAction = new QAction(QIcon::fromTheme(QStringLiteral("document-export")), i18n("Export Game..."), this);
    connect(m_exportProjectAction, &QAction::triggered, this, &MainWindow::onExportProject);
    actions->addAction(QStringLiteral("project_export"), m_exportProjectAction);

    m_runPackAction = new QAction(QIcon::fromTheme(QStringLiteral("media-playback-start")), i18n("Run Exported Pack..."), this);
    connect(m_runPackAction, &QAction::triggered, this, &MainWindow::onRunExportedPack);
    actions->addAction(QStringLiteral("project_run_pack"), m_runPackAction);

    m_runAssetPipelineAction = new QAction(QIcon::fromTheme(QStringLiteral("run-build")), i18n("Build Assets"), this);
    connect(m_runAssetPipelineAction, &QAction::triggered, this, &MainWindow::onRunAssetPipeline);
    actions->addAction(QStringLiteral("project_build_assets"), m_runAssetPipelineAction);

    m_projectSettingsAction = new QAction(QIcon::fromTheme(QStringLiteral("configure")), i18n("Project Settings..."), this);
    connect(m_projectSettingsAction, &QAction::triggered, this, &MainWindow::onProjectSettings);
    actions->addAction(QStringLiteral("project_settings"), m_projectSettingsAction);

    m_closeProjectAction = KStandardAction::close(this, &MainWindow::onCloseProject, actions);
    m_closeProjectAction->setText(i18n("Close Project"));

#if KCOLORSCHEME_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    KColorSchemeManager *colorSchemeManager = KColorSchemeManager::instance();
#else
    auto *colorSchemeManager = QCoreApplication::instance()->findChild<KColorSchemeManager *>();
    if (colorSchemeManager == nullptr) {
        colorSchemeManager = new KColorSchemeManager(this);
    }
#endif
    actions->addAction(QStringLiteral("options_color_scheme"), KColorSchemeMenu::createMenu(colorSchemeManager, actions));

    KStandardAction::preferences(this, &MainWindow::onOpenSettings, actions);
    KStandardAction::quit(this, &MainWindow::close, actions);

    auto *checkUpdatesAction = new QAction(QIcon::fromTheme(QStringLiteral("system-software-update")), i18n("Check for Updates..."), this);
    connect(checkUpdatesAction, &QAction::triggered, this, &MainWindow::onCheckForUpdates);
    actions->addAction(QStringLiteral("help_check_updates"), checkUpdatesAction);

    QAction *undoAction = m_undoGroup->createUndoAction(this, i18n("&Undo"));
    undoAction->setShortcuts(QKeySequence::Undo);
    undoAction->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
    actions->addAction(QStringLiteral("edit_undo"), undoAction);

    QAction *redoAction = m_undoGroup->createRedoAction(this, i18n("&Redo"));
    redoAction->setShortcuts(QKeySequence::Redo);
    redoAction->setIcon(QIcon::fromTheme(QStringLiteral("edit-redo")));
    actions->addAction(QStringLiteral("edit_redo"), redoAction);

    setupDockToggleActions();
    setupSceneActions();
    setupDebugActions();
    setupRunnerProcess();
}

void MainWindow::setupDockToggleActions()
{
    KActionCollection *actions = actionCollection();

    auto *toggleHierarchy = m_sceneHierarchyDock->toggleViewAction();
    toggleHierarchy->setIcon(QIcon::fromTheme(QStringLiteral("view-list-tree")));
    actions->addAction(QStringLiteral("view_scene_hierarchy"), toggleHierarchy);

    auto *toggleInspector = m_inspectorDock->toggleViewAction();
    toggleInspector->setIcon(QIcon::fromTheme(QStringLiteral("document-properties")));
    actions->addAction(QStringLiteral("view_inspector"), toggleInspector);

    auto *toggleAssets = m_assetBrowserDock->toggleViewAction();
    toggleAssets->setIcon(QIcon::fromTheme(QStringLiteral("folder-open")));
    actions->addAction(QStringLiteral("view_asset_browser"), toggleAssets);

    auto *toggleOutput = m_outputDock->toggleViewAction();
    toggleOutput->setIcon(QIcon::fromTheme(QStringLiteral("utilities-log-viewer")));
    actions->addAction(QStringLiteral("view_output_log"), toggleOutput);

    auto *toggleAnimation = m_animationDock->toggleViewAction();
    toggleAnimation->setIcon(QIcon::fromTheme(QStringLiteral("view-media-playlist")));
    actions->addAction(QStringLiteral("view_animation_timeline"), toggleAnimation);

    actions->addAction(QStringLiteral("view_mode_2d"), m_view2DAction);
    actions->addAction(QStringLiteral("view_mode_script"), m_viewScriptAction);
    actions->addAction(QStringLiteral("view_mode_ui"), m_viewUiAction);
}

void MainWindow::setupSceneActions()
{
    KActionCollection *actions = actionCollection();

    m_newSceneAction = new QAction(QIcon::fromTheme(QStringLiteral("document-new")), i18n("New Scene..."), this);
    connect(m_newSceneAction, &QAction::triggered, this, &MainWindow::onNewScene);
    actions->addAction(QStringLiteral("scene_new"), m_newSceneAction);

    m_openSceneAction = new QAction(QIcon::fromTheme(QStringLiteral("document-open")), i18n("Open Scene..."), this);
    connect(m_openSceneAction, &QAction::triggered, this, &MainWindow::onOpenScene);
    actions->addAction(QStringLiteral("scene_open"), m_openSceneAction);

    m_saveSceneAction = new QAction(QIcon::fromTheme(QStringLiteral("document-save")), i18n("Save Scene"), this);
    connect(m_saveSceneAction, &QAction::triggered, this, &MainWindow::onSaveScene);
    actions->addAction(QStringLiteral("scene_save"), m_saveSceneAction);

    m_saveSceneAsAction = new QAction(QIcon::fromTheme(QStringLiteral("document-save-as")), i18n("Save Scene As..."), this);
    connect(m_saveSceneAsAction, &QAction::triggered, this, &MainWindow::onSaveSceneAs);
    actions->addAction(QStringLiteral("scene_save_as"), m_saveSceneAsAction);

    m_playAction = new QAction(QIcon::fromTheme(QStringLiteral("media-playback-start")), i18n("Play"), this);
    m_playAction->setShortcut(QKeySequence(Qt::Key_F5));
    m_playAction->setToolTip(i18n("Save pending changes and run the project entry scene (F5)"));
    connect(m_playAction, &QAction::triggered, this, &MainWindow::onPlayProject);
    actions->addAction(QStringLiteral("scene_play"), m_playAction);

    m_playSceneAction = new QAction(QIcon::fromTheme(QStringLiteral("media-seek-forward")), i18n("Play Current Scene"), this);
    m_playSceneAction->setShortcut(QKeySequence(Qt::Key_F6));
    m_playSceneAction->setToolTip(i18n("Save pending changes and run the currently open scene in kaira_runtime_runner (F6)"));
    connect(m_playSceneAction, &QAction::triggered, this, &MainWindow::onPlayCurrentScene);
    actions->addAction(QStringLiteral("scene_play_current"), m_playSceneAction);

    m_stopAction = new QAction(QIcon::fromTheme(QStringLiteral("media-playback-stop")), i18n("Stop"), this);
    connect(m_stopAction, &QAction::triggered, this, &MainWindow::onStopProject);
    actions->addAction(QStringLiteral("scene_stop"), m_stopAction);
}

void MainWindow::setupDebugActions()
{
    KActionCollection *actions = actionCollection();

    m_debugShowCollisionsAction = new QAction(i18n("Show Collisions in Viewport"), this);
    m_debugShowCollisionsAction->setCheckable(true);
    m_debugShowCollisionsAction->setChecked(KairaEditorSettings::showCollisionsInViewport());
    connect(m_debugShowCollisionsAction, &QAction::toggled, this, [this](bool checked) {
        if (KairaEditorSettings::showCollisionsInViewport() == checked) {
            return;
        }
        KairaEditorSettings::setShowCollisionsInViewport(checked);
        KairaEditorSettings::self()->save();
        applyCollisionDebugSettings();
    });
    actions->addAction(QStringLiteral("debug_show_collisions"), m_debugShowCollisionsAction);

    m_debugVisibleCollisionsOnRunAction = new QAction(i18n("Visible Collisions on Run"), this);
    m_debugVisibleCollisionsOnRunAction->setCheckable(true);
    m_debugVisibleCollisionsOnRunAction->setChecked(KairaEditorSettings::runWithVisibleCollisions());
    m_debugVisibleCollisionsOnRunAction->setToolTip(i18n("Pass collision debug flags when launching kaira_runtime_runner (Lua projects)"));
    connect(m_debugVisibleCollisionsOnRunAction, &QAction::toggled, this, [](bool checked) {
        if (KairaEditorSettings::runWithVisibleCollisions() == checked) {
            return;
        }
        KairaEditorSettings::setRunWithVisibleCollisions(checked);
        KairaEditorSettings::self()->save();
    });
    actions->addAction(QStringLiteral("debug_visible_collisions_on_run"), m_debugVisibleCollisionsOnRunAction);
}

void MainWindow::setupRunnerProcess()
{
    m_runnerProcess = new QProcess(this);
    connect(m_runnerProcess, &QProcess::readyReadStandardOutput, this, [this]() {
        m_outputWidget->appendProcessOutput(QString::fromLocal8Bit(m_runnerProcess->readAllStandardOutput()), false);
    });
    connect(m_runnerProcess, &QProcess::readyReadStandardError, this, [this]() {
        m_outputWidget->appendProcessOutput(QString::fromLocal8Bit(m_runnerProcess->readAllStandardError()), true);
    });
    connect(m_runnerProcess, &QProcess::started, this, [this]() {
        m_outputWidget->appendMessage(i18n("Runtime started."), OutputLogWidget::LogLevel::Info);
        updateActionStates();
    });
    connect(m_runnerProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        if (exitStatus == QProcess::CrashExit) {
            const QString msg = i18n("Runtime crashed (exit code %1).", exitCode);
            m_outputWidget->appendMessage(msg, OutputLogWidget::LogLevel::Error);
            notifications::notifyRunnerError(i18n("Runtime Crashed"), msg);
        } else if (exitCode != 0) {
            const QString msg = i18n("Runtime exited with code %1.", exitCode);
            m_outputWidget->appendMessage(msg, OutputLogWidget::LogLevel::Warning);
            notifications::notifyRunnerError(i18n("Runtime Exited With Error"), msg);
        } else {
            const QString msg = i18n("Runtime finished.");
            m_outputWidget->appendMessage(msg, OutputLogWidget::LogLevel::Info);
            notifications::notifyRunnerFinished(i18n("Runtime Finished"), msg);
        }
        updateActionStates();
    });
    connect(m_runnerProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            const QString msg = i18n("Could not start kaira_runtime_runner:\n%1", m_runnerProcess->errorString());
            m_outputDock->show();
            m_outputDock->raise();
            m_outputWidget->appendMessage(msg, OutputLogWidget::LogLevel::Error);
            notifications::notifyRunnerError(i18n("Failed to Run Project"), msg);
            KMessageBox::error(this, msg, i18n("Failed to Run Project"));
        }
        updateActionStates();
    });
}

void MainWindow::onNewProject()
{
    QDialog dialog(this);
    dialog.setWindowTitle(i18n("New Project"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout();

    auto *nameEdit = new QLineEdit(QStringLiteral("NewGame"), &dialog);
    form->addRow(i18n("Project Name:"), nameEdit);

    auto *dirLayout = new QHBoxLayout();
    auto *parentDirEdit = new QLineEdit(&dialog);
    auto *browseButton = new QPushButton(i18n("Browse..."), &dialog);
    connect(browseButton, &QPushButton::clicked, &dialog, [&dialog, parentDirEdit]() {
        const QString picked = QFileDialog::getExistingDirectory(&dialog, i18n("Select Parent Directory"), parentDirEdit->text());
        if (!picked.isEmpty()) {
            parentDirEdit->setText(picked);
        }
    });
    dirLayout->addWidget(parentDirEdit, 1);
    dirLayout->addWidget(browseButton);
    form->addRow(i18n("Parent Directory:"), dirLayout);

    auto *modeCombo = new QComboBox(&dialog);
    modeCombo->addItem(i18n("Lua (kaira_runtime_runner)"), static_cast<int>(kaira::shared::ScriptingMode::Lua));
    modeCombo->addItem(i18n("C++20 (standalone executable, Lua disabled)"), static_cast<int>(kaira::shared::ScriptingMode::Cpp));
    modeCombo->addItem(i18n("Hybrid (C++20 + Lua)"), static_cast<int>(kaira::shared::ScriptingMode::Hybrid));
    form->addRow(i18n("Scripting Mode:"), modeCombo);

    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString projectName = nameEdit->text().trimmed();
    QString parentDir = parentDirEdit->text().trimmed();
    if (projectName.isEmpty()) {
        return;
    }
    if (parentDir.isEmpty()) {
        parentDir = QFileDialog::getExistingDirectory(this, i18n("Select Parent Directory"));
        if (parentDir.isEmpty()) {
            return;
        }
    }

    const auto scriptingMode = static_cast<kaira::shared::ScriptingMode>(modeCombo->currentData().toInt());
    const QString projectDirPath = QDir(parentDir).filePath(projectName);
    QDir dir;
    if (!dir.mkpath(projectDirPath)) {
        KMessageBox::error(this, i18n("Could not create project directory:\n%1", projectDirPath), i18n("Failed to Create Project"));
        return;
    }

    if (!maybeSaveChanges()) {
        return;
    }

    kaira::shared::Project created;
    created.formatVersion = kaira::shared::kProjectFormatVersion;
    created.name = projectName.toStdString();
    created.kairaVersion = KAIRA_VERSION;
    created.entryScene = kDefaultSceneRelativePath;
    created.scriptingMode = scriptingMode;

    if (scriptingMode != kaira::shared::ScriptingMode::Lua) {
        const QString targetName = ProjectBuilder::sanitizeTargetName(projectName);
        created.cppTarget = targetName.toStdString();

        const QString srcDirPath = QDir(projectDirPath).filePath(QStringLiteral("src"));
        if (!dir.mkpath(srcDirPath)) {
            KMessageBox::error(this, i18n("Could not create src directory:\n%1", srcDirPath), i18n("Failed to Create Project"));
            return;
        }

        const QString cmakePath = QDir(projectDirPath).filePath(QStringLiteral("CMakeLists.txt"));
        QFile cmakeFile(cmakePath);
        if (!cmakeFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            KMessageBox::error(this, i18n("Could not create CMakeLists.txt:\n%1", cmakePath), i18n("Failed to Create Project"));
            return;
        }
        cmakeFile.write(cppprojecttemplate::generateCMakeLists(targetName, targetName));
        cmakeFile.close();

        const QString mainCppPath = QDir(srcDirPath).filePath(QStringLiteral("main.cpp"));
        QFile mainCppFile(mainCppPath);
        if (!mainCppFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            KMessageBox::error(this, i18n("Could not create src/main.cpp:\n%1", mainCppPath), i18n("Failed to Create Project"));
            return;
        }
        const bool enableLua = (scriptingMode == kaira::shared::ScriptingMode::Hybrid);
        mainCppFile.write(cppprojecttemplate::generateMainCpp(enableLua));
        mainCppFile.close();
    }

    kaira::shared::Scene defaultScene;
    defaultScene.name = "Main";
    const QString scenePath = QDir(projectDirPath).filePath(QString::fromLatin1(kDefaultSceneRelativePath));
    const auto sceneResult = kaira::shared::saveScene(defaultScene, scenePath.toStdString());
    if (!sceneResult.ok) {
        KMessageBox::error(this, QString::fromStdString(sceneResult.error), i18n("Failed to Create Default Scene"));
        return;
    }

    const QString manifestPath = QDir(projectDirPath).filePath(QString::fromLatin1(kaira::shared::kProjectManifestFilename));
    const auto result = kaira::shared::saveProject(created, manifestPath.toStdString());
    if (!result.ok) {
        KMessageBox::error(this, QString::fromStdString(result.error), i18n("Failed to Create Project"));
        return;
    }

    m_project = std::move(created);
    m_projectPath = QFileInfo(manifestPath).absoluteFilePath();
    m_hasProject = true;
    resetSceneTabsToSingle(std::move(defaultScene), QFileInfo(scenePath).absoluteFilePath(), false);
    m_fileSystemWidget->setRootPath(projectDir());
    m_inspectorWidget->setProjectRoot(projectDir());
    m_hierarchyWidget->setProjectRoot(projectDir());
    m_viewportWindow->setProjectRoot(projectDir());
    m_viewportWindow->setDefaultTextureFilter(m_project.textureFilter);
    m_viewportWindow->setGravity(m_project.gravity);
    m_uiWorkspace->setProjectRoot(projectDir());
    m_recentProjectsAction->addUrl(QUrl::fromLocalFile(m_projectPath));
    resetSceneView();
    updateActionStates();
    updateWindowTitle();
}

void MainWindow::onOpenProject()
{
    const QString path = QFileDialog::getOpenFileName(this, i18n("Open Project"), QString(), i18n("Kaira Project (project.kaira *.kaira);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    openProjectFromPath(path);
}

void MainWindow::onOpenRecentProject(const QUrl &url)
{
    if (!url.isLocalFile()) {
        KMessageBox::error(this, i18n("Only local project files are supported:\n%1", url.toDisplayString()), i18n("Failed to Open Project"));
        return;
    }

    const QString path = url.toLocalFile();
    if (!openProjectFromPath(path)) {
        m_recentProjectsAction->removeUrl(url);
    }
}

bool MainWindow::openProjectFromPath(const QString &path)
{
    if (!maybeSaveChanges()) {
        return false;
    }

    kaira::shared::Project loaded;
    const auto result = kaira::shared::loadProject(path.toStdString(), loaded);
    if (!result.ok) {
        KMessageBox::error(this, i18n("Could not open project file:\n%1\n\n%2", path, QString::fromStdString(result.error)), i18n("Failed to Open Project"));
        return false;
    }

    m_project = std::move(loaded);
    m_projectPath = QFileInfo(path).absoluteFilePath();
    m_hasProject = true;
    m_isDirty = false;

    if (result.migrated) {
        const auto reply = KMessageBox::questionTwoActions(this,
                                                           i18n("This project uses format v%1, but the current version is v%2.\n\n"
                                                                "Convert and save it to the new format now?\n%3",
                                                                result.loadedVersion,
                                                                kaira::shared::kProjectFormatVersion,
                                                                m_projectPath),
                                                           i18n("Convert Project Format"),
                                                           KGuiItem(i18n("Convert")),
                                                           KGuiItem(i18n("Not Now")));
        if (reply == KMessageBox::PrimaryAction) {
            const auto saveResult = kaira::shared::saveProject(m_project, m_projectPath.toStdString());
            if (!saveResult.ok) {
                KMessageBox::error(this,
                                   i18n("Could not save converted project:\n%1\n\n%2", m_projectPath, QString::fromStdString(saveResult.error)),
                                   i18n("Failed to Convert Project"));
            } else if (m_outputWidget != nullptr) {
                m_outputWidget->appendMessage(
                    i18n("Converted project format from v%1 to v%2 (%3).", result.loadedVersion, kaira::shared::kProjectFormatVersion, m_projectPath),
                    OutputLogWidget::LogLevel::Info);
            }
        } else if (m_outputWidget != nullptr) {
            m_outputWidget->appendMessage(i18n("Opened project format v%1 in memory (%2). Saving will write v%3.",
                                               result.loadedVersion,
                                               m_projectPath,
                                               kaira::shared::kProjectFormatVersion),
                                          OutputLogWidget::LogLevel::Info);
        }
    }

    kaira::shared::Scene entryScene;
    QString entryAbsPath;
    if (!m_project.entryScene.empty()) {
        const QString entryPath = resolveScenePath(QString::fromStdString(m_project.entryScene));
        loadSceneInto(entryPath, entryScene, entryAbsPath);
    }

    resetSceneTabsToSingle(std::move(entryScene), entryAbsPath, false);
    resetSceneView();
    m_fileSystemWidget->setRootPath(projectDir());
    m_inspectorWidget->setProjectRoot(projectDir());
    m_hierarchyWidget->setProjectRoot(projectDir());
    m_viewportWindow->setProjectRoot(projectDir());
    m_viewportWindow->setDefaultTextureFilter(m_project.textureFilter);
    m_viewportWindow->setGravity(m_project.gravity);
    m_uiWorkspace->setProjectRoot(projectDir());
    m_recentProjectsAction->addUrl(QUrl::fromLocalFile(m_projectPath));
    updateActionStates();
    updateWindowTitle();
    return true;
}

bool MainWindow::saveProjectManifestToPath(const QString &path)
{
    const auto result = kaira::shared::saveProject(m_project, path.toStdString());
    if (!result.ok) {
        KMessageBox::error(this, i18n("Could not save project file:\n%1\n\n%2", path, QString::fromStdString(result.error)), i18n("Failed to Save Project"));
        return false;
    }

    m_projectPath = QFileInfo(path).absoluteFilePath();
    m_hasProject = true;
    m_projectDirty = false;
    m_fileSystemWidget->setRootPath(projectDir());
    m_inspectorWidget->setProjectRoot(projectDir());
    m_hierarchyWidget->setProjectRoot(projectDir());
    m_viewportWindow->setProjectRoot(projectDir());
    m_viewportWindow->setDefaultTextureFilter(m_project.textureFilter);
    m_viewportWindow->setGravity(m_project.gravity);
    m_uiWorkspace->setProjectRoot(projectDir());
    m_recentProjectsAction->addUrl(QUrl::fromLocalFile(m_projectPath));
    updateActionStates();
    updateWindowTitle();
    return true;
}

bool MainWindow::saveAllDirtyScenes()
{
    syncActiveSceneTab();
    const int originalIndex = m_activeSceneTab;
    bool ok = true;

    for (int i = 0; i < m_sceneTabs.size(); ++i) {
        if (!m_sceneTabs[i].isDirty) {
            continue;
        }
        if (m_sceneTabs[i].path.isEmpty()) {
            switchToSceneTab(i);
            if (!onSaveSceneAs()) {
                ok = false;
                break;
            }
            continue;
        }
        if (i == m_activeSceneTab) {
            if (!saveSceneToPath(m_scenePath)) {
                ok = false;
                break;
            }
            continue;
        }
        const auto sceneResult = kaira::shared::saveScene(m_sceneTabs[i].scene, m_sceneTabs[i].path.toStdString());
        if (!sceneResult.ok) {
            KMessageBox::error(this,
                               i18n("Could not save scene file:\n%1\n\n%2", m_sceneTabs[i].path, QString::fromStdString(sceneResult.error)),
                               i18n("Failed to Save Scene"));
            ok = false;
            break;
        }
        m_sceneTabs[i].isDirty = false;
        if (m_sceneTabs[i].undoStack != nullptr) {
            m_sceneTabs[i].undoStack->setClean();
        }
    }

    if (ok && m_activeSceneTab != originalIndex && originalIndex >= 0 && originalIndex < m_sceneTabs.size()) {
        switchToSceneTab(originalIndex);
    }
    updateSceneTabBar();
    updateWindowTitle();
    return ok;
}

bool MainWindow::saveProjectAndScene()
{
    if (!m_hasProject) {
        return false;
    }

    if (!saveAllDirtyScenes()) {
        return false;
    }
    if (!m_projectDirty) {
        return true;
    }
    if (m_projectPath.isEmpty()) {
        return onSaveProjectAs();
    }
    return saveProjectManifestToPath(m_projectPath);
}

bool MainWindow::onSaveProject()
{
    commitFocusedInput();

    const bool onScriptTab = (m_centerStack != nullptr && m_centerStack->currentWidget() == m_scriptEditor);
    if (onScriptTab) {
        if (m_scriptEditor != nullptr && !m_scriptEditor->currentFilePath().isEmpty()) {
            return m_scriptEditor->saveCurrentFile();
        }
        return false;
    }

    const bool onUiTab = (m_centerStack != nullptr && m_centerStack->currentWidget() == m_uiWorkspace);
    if (onUiTab) {
        if (m_hasProject && m_projectDirty) {
            return saveProjectManifestToPath(m_projectPath);
        }
        return true;
    }

    if (!m_hasProject) {
        return false;
    }
    return onSaveScene();
}

bool MainWindow::onSaveAll()
{
    commitFocusedInput();

    bool ok = true;
    if (m_scriptEditor != nullptr && m_scriptEditor->hasModifiedFiles()) {
        if (!m_scriptEditor->saveAllModified()) {
            ok = false;
        }
    }
    if (m_hasProject) {
        if (!saveAllDirtyScenes()) {
            ok = false;
        }
        if (m_projectDirty) {
            if (m_projectPath.isEmpty()) {
                if (!onSaveProjectAs()) {
                    ok = false;
                }
            } else if (!saveProjectManifestToPath(m_projectPath)) {
                ok = false;
            }
        }
    }
    return ok;
}

bool MainWindow::onSaveProjectAs()
{
    if (!m_hasProject) {
        return false;
    }

    const QString path =
        QFileDialog::getSaveFileName(this, i18n("Save Project As"), m_projectPath, i18n("Kaira Project (project.kaira *.kaira);;All Files (*)"));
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
    if (m_scenePath.isEmpty()) {
        if (!onSaveSceneAs()) {
            return false;
        }
    } else if (m_isDirty) {
        if (!saveSceneToPath(m_scenePath)) {
            return false;
        }
    }

    return saveProjectManifestToPath(path);
}

void MainWindow::onCloseProject()
{
    if (!maybeSaveChanges()) {
        return;
    }

    m_project = {};
    m_projectPath.clear();
    m_hasProject = false;
    m_projectDirty = false;
    resetSceneTabsToSingle({}, {}, false);
    m_fileSystemWidget->clearRootPath();
    m_inspectorWidget->setProjectRoot(QString());
    m_hierarchyWidget->setProjectRoot(QString());
    m_viewportWindow->setProjectRoot(QString());
    m_uiWorkspace->clearProjectRoot();
    resetSceneView();
    updateActionStates();
    updateWindowTitle();
}

void MainWindow::onOpenSceneFromBrowser(const QString &path)
{
    openSceneInTab(path);
}

void MainWindow::onOpenFileInScriptEditor(const QString &path)
{
    if (m_scriptEditor == nullptr) {
        return;
    }

    if (m_scriptEditor->openFile(path)) {
        onSwitchToScriptEditor();
    }
}

void MainWindow::onPreviewUiDocument(const QString &path)
{
    if (m_uiWorkspace == nullptr) {
        return;
    }

    m_uiWorkspace->previewDocument(path);
    onSwitchToUiWorkspace();
}

void MainWindow::onPreviewFont(const QString &path)
{
    if (m_uiWorkspace == nullptr) {
        return;
    }

    m_uiWorkspace->previewFont(path);
    onSwitchToUiWorkspace();
}

void MainWindow::onSwitchToViewport()
{
    if (m_centerStack != nullptr) {
        m_centerStack->setCurrentIndex(0);
    }
    if (m_view2DAction != nullptr) {
        m_view2DAction->setChecked(true);
    }
    if (m_viewportToolGroup != nullptr) {
        m_viewportToolGroup->setEnabled(true);
    }
}

void MainWindow::onSwitchToScriptEditor()
{
    if (m_centerStack != nullptr) {
        m_centerStack->setCurrentIndex(1);
    }
    if (m_viewScriptAction != nullptr) {
        m_viewScriptAction->setChecked(true);
    }
    // disable single-key viewport tool shortcuts (Q/W/E/R) so they don't swallow typing in KTextEditor
    if (m_viewportToolGroup != nullptr) {
        m_viewportToolGroup->setEnabled(false);
    }
}

void MainWindow::onSwitchToUiWorkspace()
{
    if (m_centerStack != nullptr) {
        m_centerStack->setCurrentIndex(2);
    }
    if (m_viewUiAction != nullptr) {
        m_viewUiAction->setChecked(true);
    }
    if (m_viewportToolGroup != nullptr) {
        m_viewportToolGroup->setEnabled(false);
    }
}

void MainWindow::onNewScene()
{
    bool ok = false;
    const QString sceneName = QInputDialog::getText(this, i18n("New Scene"), i18n("Scene name:"), QLineEdit::Normal, QStringLiteral("NewScene"), &ok).trimmed();
    if (!ok || sceneName.isEmpty()) {
        return;
    }

    kaira::shared::Scene newScene;
    newScene.name = sceneName.toStdString();

    syncActiveSceneTab();
    QUndoStack *stack = createSceneUndoStack();
    m_sceneTabs.append({newScene, {}, stack, true});
    const int newIndex = static_cast<int>(m_sceneTabs.size()) - 1;
    m_activeSceneTab = newIndex;
    m_scene = std::move(newScene);
    m_scenePath.clear();
    m_isDirty = true;
    bindActiveUndoStack(stack);
    resetSceneView();
    updateSceneTabBar();
    onSwitchToViewport();
    updateWindowTitle();
}

void MainWindow::onOpenScene()
{
    const QString lastSceneDir = KairaEditorSettings::lastSceneDir();
    const QString startDir = lastSceneDir.isEmpty() ? projectDir() : lastSceneDir;

    const QString path = QFileDialog::getOpenFileName(this, i18n("Open Scene"), startDir, i18n("Kaira Scene (*.kscene);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    openSceneInTab(path);
}

bool MainWindow::onSaveScene()
{
    commitFocusedInput();

    if (m_scenePath.isEmpty()) {
        return onSaveSceneAs();
    }
    return saveSceneToPath(m_scenePath);
}

bool MainWindow::onSaveSceneAs()
{
    commitFocusedInput();

    QString startPath = m_scenePath;
    if (startPath.isEmpty()) {
        const QString savedDir = KairaEditorSettings::lastSceneDir();
        const QString lastDir = savedDir.isEmpty() ? projectDir() : savedDir;
        if (!lastDir.isEmpty()) {
            startPath = QDir(lastDir).filePath(QString::fromStdString(m_scene.name) + QStringLiteral(".kscene"));
        }
    }

    const QString path = QFileDialog::getSaveFileName(this, i18n("Save Scene As"), startPath, i18n("Kaira Scene (*.kscene);;All Files (*)"));
    if (path.isEmpty()) {
        return false;
    }

    QString targetPath = path;
    if (QFileInfo(targetPath).suffix().isEmpty()) {
        targetPath += QStringLiteral(".kscene");
    }
    return saveSceneToPath(targetPath);
}

bool MainWindow::loadSceneInto(const QString &path, kaira::shared::Scene &outScene, QString &outAbsolutePath)
{
    kaira::shared::Scene loaded;
    const auto result = kaira::shared::loadScene(path.toStdString(), loaded);
    if (!result.ok) {
        KMessageBox::error(this, i18n("Could not open scene file:\n%1\n\n%2", path, QString::fromStdString(result.error)), i18n("Failed to Open Scene"));
        return false;
    }

    const QString absPath = QFileInfo(path).absoluteFilePath();
    KairaEditorSettings::setLastSceneDir(QFileInfo(absPath).absolutePath());
    KairaEditorSettings::self()->save();

    if (result.migrated) {
        const auto reply = KMessageBox::questionTwoActions(this,
                                                           i18n("This scene uses format v%1, but the current version is v%2.\n\n"
                                                                "Convert and save it to the new format now?\n%3",
                                                                result.loadedVersion,
                                                                kaira::shared::kSceneFormatVersion,
                                                                absPath),
                                                           i18n("Convert Scene Format"),
                                                           KGuiItem(i18n("Convert")),
                                                           KGuiItem(i18n("Not Now")));
        if (reply == KMessageBox::PrimaryAction) {
            const auto saveResult = kaira::shared::saveScene(loaded, absPath.toStdString());
            if (!saveResult.ok) {
                KMessageBox::error(this,
                                   i18n("Could not save converted scene:\n%1\n\n%2", absPath, QString::fromStdString(saveResult.error)),
                                   i18n("Failed to Convert Scene"));
            } else if (m_outputWidget != nullptr) {
                m_outputWidget->appendMessage(
                    i18n("Converted scene format from v%1 to v%2 (%3).", result.loadedVersion, kaira::shared::kSceneFormatVersion, absPath),
                    OutputLogWidget::LogLevel::Info);
            }
        } else if (m_outputWidget != nullptr) {
            m_outputWidget->appendMessage(
                i18n("Opened scene format v%1 in memory (%2). Saving will write v%3.", result.loadedVersion, absPath, kaira::shared::kSceneFormatVersion),
                OutputLogWidget::LogLevel::Info);
        }
    }

    outScene = std::move(loaded);
    outAbsolutePath = absPath;
    return true;
}

bool MainWindow::loadSceneFromPath(const QString &path)
{
    return loadSceneInto(path, m_scene, m_scenePath);
}

bool MainWindow::saveSceneToPath(const QString &path)
{
    const auto result = kaira::shared::saveScene(m_scene, path.toStdString());
    if (!result.ok) {
        KMessageBox::error(this, i18n("Could not save scene file:\n%1\n\n%2", path, QString::fromStdString(result.error)), i18n("Failed to Save Scene"));
        return false;
    }

    m_scenePath = QFileInfo(path).absoluteFilePath();
    m_isDirty = false;
    m_undoStack->setClean();
    updateSceneTabBar();
    KairaEditorSettings::setLastSceneDir(QFileInfo(m_scenePath).absolutePath());
    KairaEditorSettings::self()->save();

    if (m_hasProject && m_project.entryScene.empty()) {
        const QDir base(projectDir());
        const QString relative = base.relativeFilePath(m_scenePath);
        if (!relative.startsWith(QStringLiteral(".."))) {
            m_project.entryScene = relative.toStdString();
            const auto projectResult = kaira::shared::saveProject(m_project, m_projectPath.toStdString());
            if (!projectResult.ok) {
                KMessageBox::error(this,
                                   i18n("Could not update project entry scene:\n%1\n\n%2", m_projectPath, QString::fromStdString(projectResult.error)),
                                   i18n("Failed to Update Project"));
            }
        }
    }

    updateWindowTitle();
    return true;
}

void MainWindow::resetSceneView()
{
    if (m_hierarchyWidget != nullptr) {
        m_hierarchyWidget->rebuild();
    }
    if (m_inspectorWidget != nullptr) {
        m_inspectorWidget->setEntities({});
    }
    if (m_viewportWindow != nullptr) {
        m_viewportWindow->setSelectedEntities({});
    }
    if (m_animationWidget != nullptr) {
        m_animationWidget->setScene(&m_scene);
    }
}

void MainWindow::commitFocusedInput()
{
    QWidget *focused = focusWidget();
    if (focused == nullptr) {
        return;
    }
    if (auto *spin = qobject_cast<QAbstractSpinBox *>(focused)) {
        spin->interpretText();
        spin->clearFocus();
        return;
    }
    if (qobject_cast<QLineEdit *>(focused) != nullptr) {
        if (auto *parentSpin = qobject_cast<QAbstractSpinBox *>(focused->parentWidget())) {
            parentSpin->interpretText();
        }
        focused->clearFocus();
    }
}

bool MainWindow::maybeSaveChanges()
{
    commitFocusedInput();

    if (m_scriptEditor != nullptr && !m_scriptEditor->closeAllTabs()) {
        return false;
    }

    syncActiveSceneTab();
    for (int i = 0; i < m_sceneTabs.size(); ++i) {
        if (!m_sceneTabs[i].isDirty) {
            continue;
        }
        if (i != m_activeSceneTab) {
            switchToSceneTab(i);
        }
        const QString name = sceneTabTitle(m_sceneTabs[i]).remove(QStringLiteral(" *"));
        const auto reply = KMessageBox::warningTwoActionsCancel(this,
                                                                i18n("Scene '%1' has unsaved changes. Do you want to save them before continuing?", name),
                                                                i18n("Unsaved Changes"),
                                                                KStandardGuiItem::save(),
                                                                KStandardGuiItem::discard());

        if (reply == KMessageBox::Cancel) {
            return false;
        }
        if (reply == KMessageBox::PrimaryAction && !onSaveScene()) {
            return false;
        }
    }

    if (m_hasProject && m_projectDirty) {
        const auto reply = KMessageBox::warningTwoActionsCancel(this,
                                                                i18n("Project settings in '%1' have unsaved changes. Save before continuing?", m_projectPath),
                                                                i18n("Unsaved Project Settings"),
                                                                KStandardGuiItem::save(),
                                                                KStandardGuiItem::discard());
        if (reply == KMessageBox::Cancel) {
            return false;
        }
        if (reply == KMessageBox::PrimaryAction && !saveProjectManifestToPath(m_projectPath)) {
            return false;
        }
    }
    return true;
}

QString MainWindow::projectDir() const
{
    if (m_projectPath.isEmpty()) {
        return {};
    }
    return QFileInfo(m_projectPath).absolutePath();
}

QString MainWindow::resolveScenePath(const QString &path) const
{
    if (QFileInfo(path).isAbsolute() || projectDir().isEmpty()) {
        return path;
    }
    return QDir(projectDir()).filePath(path);
}

QString MainWindow::findRuntimeRunner() const
{
    const QString customPath = KairaEditorSettings::runtimeRunnerPath();
    if (!customPath.isEmpty()) {
        const QFileInfo customInfo(customPath);
        if (customInfo.exists() && customInfo.isExecutable()) {
            return customInfo.absoluteFilePath();
        }
    }

    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString exeName = QStringLiteral("kaira_runtime_runner.exe");
#else
    const QString exeName = QStringLiteral("kaira_runtime_runner");
#endif
    const QStringList candidates = {
        QDir(appDir).filePath(exeName),
        QDir(appDir).filePath(QStringLiteral("../runtime/") + exeName),
    };
    for (const QString &candidate : candidates) {
        const QFileInfo info(candidate);
        if (info.exists() && info.isExecutable()) {
            return info.absoluteFilePath();
        }
    }
    return QStandardPaths::findExecutable(QStringLiteral("kaira_runtime_runner"));
}

QString MainWindow::resolveKairaSourceDir() const
{
    const QString configured = KairaEditorSettings::kairaSourcePath().trimmed();
    if (!configured.isEmpty()) {
        return configured;
    }

#ifdef KAIRA_DEFAULT_SOURCE_DIR
    const QString defaultDir = QString::fromUtf8(KAIRA_DEFAULT_SOURCE_DIR);
    if (!defaultDir.isEmpty() && QFileInfo::exists(QDir(defaultDir).filePath(QStringLiteral("CMakeLists.txt")))) {
        return defaultDir;
    }
#endif

    return {};
}

ProjectBuildOptions MainWindow::currentBuildOptions() const
{
    ProjectBuildOptions options;
    options.buildType = KairaEditorSettings::defaultBuildType();
    options.cmakePath = KairaEditorSettings::cMakePath();
    options.kairaSourceDir = resolveKairaSourceDir();
    options.cCompilerPath = KairaEditorSettings::cCompilerPath();
    options.cppCompilerPath = KairaEditorSettings::cppCompilerPath();
    if (!m_project.cppTarget.empty()) {
        options.targetName = QString::fromStdString(m_project.cppTarget);
    }
    return options;
}

bool MainWindow::isCppProject() const
{
    return m_hasProject && m_project.scriptingMode != kaira::shared::ScriptingMode::Lua;
}

void MainWindow::launchExecutable(const QString &executablePath, bool isCustomCppBinary, const QString &sceneOverridePath)
{
    m_outputDock->show();
    m_outputDock->raise();
    m_outputWidget->appendMessage(i18n("Launching %1...", executablePath), OutputLogWidget::LogLevel::Info);

    m_runnerProcess->setWorkingDirectory(projectDir());
    m_runnerProcess->setProcessChannelMode(QProcess::SeparateChannels);
    QStringList args{m_projectPath};
    if (!isCustomCppBinary && !sceneOverridePath.isEmpty()) {
        args.append(QStringLiteral("--scene"));
        args.append(sceneOverridePath);
    }
    if (!isCustomCppBinary && KairaEditorSettings::runWithVisibleCollisions()) {
        args.append(QStringLiteral("--debug-collisions"));
        args.append(QStringLiteral("--collision-fill=%1").arg(KairaEditorSettings::collisionDrawFill() ? 1 : 0));
        args.append(QStringLiteral("--collision-fill-alpha=%1").arg(KairaEditorSettings::collisionFillAlpha(), 0, 'f', 3));
        args.append(QStringLiteral("--collision-color-static=%1").arg(KairaEditorSettings::collisionColorStatic().name(QColor::HexArgb)));
        args.append(QStringLiteral("--collision-color-dynamic=%1").arg(KairaEditorSettings::collisionColorDynamic().name(QColor::HexArgb)));
        args.append(QStringLiteral("--collision-color-kinematic=%1").arg(KairaEditorSettings::collisionColorKinematic().name(QColor::HexArgb)));
        args.append(QStringLiteral("--collision-color-trigger=%1").arg(KairaEditorSettings::collisionColorTrigger().name(QColor::HexArgb)));
        args.append(QStringLiteral("--collision-color-tilemap=%1").arg(KairaEditorSettings::collisionColorTilemap().name(QColor::HexArgb)));
    }
    m_runnerProcess->start(executablePath, args);
    updateActionStates();
}

void MainWindow::onBuildProject()
{
    if (!isCppProject() || m_projectBuilder == nullptr || m_projectBuilder->isBuilding()) {
        return;
    }

    if (!onSaveAll()) {
        return;
    }

    m_outputDock->show();
    m_outputDock->raise();
    m_outputWidget->clear();
    m_projectBuilder->build(projectDir(), m_project, currentBuildOptions());
}

void MainWindow::onPlayProject()
{
    if (!m_hasProject || m_projectPath.isEmpty()) {
        return;
    }

    if (m_runnerProcess != nullptr && m_runnerProcess->state() != QProcess::NotRunning) {
        return;
    }
    if (m_projectBuilder != nullptr && m_projectBuilder->isBuilding()) {
        return;
    }

    if (!onSaveAll()) {
        return;
    }

    if (isCppProject()) {
        const ProjectBuildOptions options = currentBuildOptions();
        const QString buildDir = ProjectBuilder::buildDirForProject(projectDir(), m_project, options.buildType);
        const QString exePath = ProjectBuilder::findExecutable(projectDir(), buildDir, m_project, options.buildType);

        if (exePath.isEmpty() || ProjectBuilder::needsRebuild(projectDir(), buildDir, exePath)) {
            m_launchAfterBuild = true;
            m_outputWidget->clear();
            m_outputDock->show();
            m_outputDock->raise();
            m_projectBuilder->build(projectDir(), m_project, options);
            return;
        }

        m_outputWidget->clear();
        launchExecutable(exePath, true);
        return;
    }

    const QString runnerPath = findRuntimeRunner();
    if (runnerPath.isEmpty()) {
        KMessageBox::error(this, i18n("Could not find kaira_runtime_runner. Make sure the runtime runner target is built."), i18n("Failed to Run Project"));
        return;
    }

    m_outputWidget->clear();
    launchExecutable(runnerPath, false);
}

void MainWindow::onPlayCurrentScene()
{
    if (!m_hasProject || m_projectPath.isEmpty() || isCppProject()) {
        return;
    }

    if (m_runnerProcess != nullptr && m_runnerProcess->state() != QProcess::NotRunning) {
        return;
    }
    if (m_projectBuilder != nullptr && m_projectBuilder->isBuilding()) {
        return;
    }

    if (!onSaveAll()) {
        return;
    }
    if (m_scenePath.isEmpty() && !onSaveSceneAs()) {
        return;
    }
    if (m_scenePath.isEmpty()) {
        return;
    }

    const QString runnerPath = findRuntimeRunner();
    if (runnerPath.isEmpty()) {
        KMessageBox::error(this, i18n("Could not find kaira_runtime_runner. Make sure the runtime runner target is built."), i18n("Failed to Run Scene"));
        return;
    }

    m_outputWidget->clear();
    launchExecutable(runnerPath, false, m_scenePath);
}

void MainWindow::onStopProject()
{
    if (m_runnerProcess != nullptr && m_runnerProcess->state() != QProcess::NotRunning) {
        m_runnerProcess->terminate();
    }
}

void MainWindow::onExportProject()
{
    if (!m_hasProject || m_projectPath.isEmpty()) {
        return;
    }

    commitFocusedInput();

    if (m_scriptEditor != nullptr && !m_scriptEditor->saveAllModified()) {
        return;
    }
    if (m_isDirty && !saveProjectAndScene()) {
        return;
    }

    QString cppExecutablePath;
    if (isCppProject()) {
        const ProjectBuildOptions buildOptions = currentBuildOptions();
        const QString buildDir = ProjectBuilder::buildDirForProject(projectDir(), m_project, buildOptions.buildType);
        cppExecutablePath = ProjectBuilder::findExecutable(projectDir(), buildDir, m_project, buildOptions.buildType);
    }

    ExportDialog dialog(projectDir(), m_project, findRuntimeRunner(), cppExecutablePath, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const ExportDialogResult exportCfg = dialog.result();
    if (m_toolRunner == nullptr) {
        m_toolRunner = new ToolRunner(this, m_outputWidget, this);
    }

    QStringList args = {
        QStringLiteral("--project"),
        projectDir(),
        QStringLiteral("--output"),
        exportCfg.outputPath,
        QStringLiteral("--progress"),
    };

    const bool isStandalone = (exportCfg.mode == exporter::ExportMode::Standalone);
    if (isStandalone) {
        args.append(QStringLiteral("--standalone"));
        args.append(QStringLiteral("--target"));
        args.append(exportCfg.target == exporter::ExportTarget::Windows ? QStringLiteral("windows") : QStringLiteral("linux"));
        if (!exportCfg.runnerPath.isEmpty()) {
            args.append(QStringLiteral("--runner"));
            args.append(exportCfg.runnerPath);
        }
        if (!exportCfg.executableName.isEmpty()) {
            args.append(QStringLiteral("--exe-name"));
            args.append(exportCfg.executableName);
        }
        if (!exportCfg.embedIcon) {
            args.append(QStringLiteral("--no-embed-icon"));
        } else if (!exportCfg.iconPath.isEmpty()) {
            const QFileInfo iconInfo(exportCfg.iconPath);
            const QString resolvedIcon = iconInfo.isRelative() ? QDir(projectDir()).filePath(exportCfg.iconPath) : exportCfg.iconPath;
            args.append(QStringLiteral("--icon"));
            args.append(resolvedIcon);
        }
    }
    if (exportCfg.cookAssets) {
        args.append(QStringLiteral("--cook"));
    }
    if (exportCfg.validateProject) {
        args.append(QStringLiteral("--validate"));
    }
    for (const QString &pattern : exportCfg.extraExcludes) {
        args.append(QStringLiteral("--exclude"));
        args.append(pattern);
    }

    const QString successMessage =
        isStandalone ? i18n("Exported standalone game to %1", exportCfg.outputPath) : i18n("Exported game bundle to %1", exportCfg.outputPath);

    m_outputDock->show();
    m_outputDock->raise();

    auto onFinished = [this, exportCfg, isStandalone](bool success) {
        if (!success || !exportCfg.runAfterExport) {
            return;
        }

        if (m_runnerProcess->state() != QProcess::NotRunning) {
            m_runnerProcess->terminate();
            if (!m_runnerProcess->waitForFinished(1500)) {
                m_runnerProcess->kill();
                m_runnerProcess->waitForFinished(1000);
            }
        }

        if (isStandalone) {
            const QString exePath = QDir(exportCfg.outputPath).filePath(exportCfg.executableName);
            m_outputDock->show();
            m_outputDock->raise();
            m_outputWidget->appendMessage(i18n("Launching exported game: %1", exePath), OutputLogWidget::LogLevel::Info);
            m_runnerProcess->setWorkingDirectory(exportCfg.outputPath);
            m_runnerProcess->start(exePath, {});
            updateActionStates();
            return;
        }

        if (!exportCfg.outputPath.toLower().endsWith(QStringLiteral(".zip"))) {
            return;
        }

        const QString runnerPath = findRuntimeRunner();
        if (runnerPath.isEmpty()) {
            const QString msg = i18n("Could not locate kaira_runtime_runner.");
            m_outputWidget->appendMessage(msg, OutputLogWidget::LogLevel::Error);
            KMessageBox::error(this, msg, i18n("Failed to Run Pack"));
            return;
        }

        m_outputDock->show();
        m_outputDock->raise();
        m_outputWidget->appendMessage(i18n("Launching pack: %1", exportCfg.outputPath), OutputLogWidget::LogLevel::Info);
        m_runnerProcess->setWorkingDirectory(QFileInfo(exportCfg.outputPath).absolutePath());
        m_runnerProcess->start(runnerPath, {QStringLiteral("--pack"), exportCfg.outputPath});
        updateActionStates();
    };

    m_toolRunner->run(QStringLiteral("kaira_export"),
                      args,
                      isStandalone ? i18n("Exporting Standalone Game...") : i18n("Exporting Game Bundle..."),
                      i18n("Export Finished"),
                      successMessage,
                      onFinished);
}

void MainWindow::onRunExportedPack()
{
    const QString packPath =
        QFileDialog::getOpenFileName(this, i18n("Run Exported Pack"), m_hasProject ? projectDir() : QString(), i18n("ZIP Archive (*.zip)"));
    if (packPath.isEmpty()) {
        return;
    }

    const QString runnerPath = findRuntimeRunner();
    if (runnerPath.isEmpty()) {
        const QString msg = i18n("Could not locate kaira_runtime_runner.");
        m_outputDock->show();
        m_outputDock->raise();
        m_outputWidget->appendMessage(msg, OutputLogWidget::LogLevel::Error);
        KMessageBox::error(this, msg, i18n("Failed to Run Pack"));
        return;
    }

    if (m_runnerProcess->state() != QProcess::NotRunning) {
        m_runnerProcess->terminate();
        if (!m_runnerProcess->waitForFinished(1500)) {
            m_runnerProcess->kill();
            m_runnerProcess->waitForFinished(1000);
        }
    }

    m_outputDock->show();
    m_outputDock->raise();
    m_outputWidget->appendMessage(i18n("Launching pack: %1", packPath), OutputLogWidget::LogLevel::Info);
    m_runnerProcess->setWorkingDirectory(QFileInfo(packPath).absolutePath());
    m_runnerProcess->start(runnerPath, {QStringLiteral("--pack"), packPath});
    updateActionStates();
}

void MainWindow::onRunAssetPipeline()
{
    if (!m_hasProject || m_projectPath.isEmpty()) {
        return;
    }

    if (m_toolRunner == nullptr) {
        m_toolRunner = new ToolRunner(this, m_outputWidget, this);
    }

    const QStringList args = {
        QStringLiteral("all"),
        QStringLiteral("--project"),
        projectDir(),
        QStringLiteral("--progress"),
    };

    m_toolRunner->run(QStringLiteral("kaira_asset_pipeline"),
                      args,
                      i18n("Building Assets..."),
                      i18n("Asset Pipeline Finished"),
                      i18n("Processed project assets successfully."));
}

void MainWindow::onSceneModified()
{
    m_isDirty = true;
    updateSceneTabBar();
    updateWindowTitle();
}

void MainWindow::onProjectSettings()
{
    if (!m_hasProject) {
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(i18n("Project Settings"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout();

    auto *nameEdit = new QLineEdit(QString::fromStdString(m_project.name), &dialog);
    form->addRow(i18n("Project Name"), nameEdit);

    auto *entrySceneEdit = new QLineEdit(QString::fromStdString(m_project.entryScene), &dialog);
    form->addRow(i18n("Entry Scene"), entrySceneEdit);

    auto *iconRow = new QHBoxLayout();
    auto *iconEdit = new QLineEdit(QString::fromStdString(m_project.icon), &dialog);
    iconEdit->setPlaceholderText(i18n("Default Kaira logo (PNG, JPEG, BMP, or TGA relative to project)"));
    auto *iconBrowseButton = new QPushButton(i18n("Browse..."), &dialog);
    connect(iconBrowseButton, &QPushButton::clicked, &dialog, [this, &dialog, iconEdit]() {
        const QString chosen = QFileDialog::getOpenFileName(&dialog,
                                                            i18n("Select Application Icon"),
                                                            projectDir(),
                                                            i18n("Image Files (*.png *.jpg *.jpeg *.bmp *.tga);;All Files (*)"));
        if (chosen.isEmpty()) {
            return;
        }
        const QDir root(projectDir());
        const QString rel = QDir::cleanPath(root.relativeFilePath(chosen));
        if (rel.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(rel)) {
            KMessageBox::information(&dialog,
                                     i18n("This image is outside the project directory. Exported game archives will not include it, so the runtime window "
                                          "icon will fall back to the default Kaira logo on other machines."),
                                     i18n("External Application Icon"));
            iconEdit->setText(chosen);
            return;
        }
        iconEdit->setText(rel);
    });
    iconRow->addWidget(iconEdit, 1);
    iconRow->addWidget(iconBrowseButton);
    form->addRow(i18n("Application Icon"), iconRow);

    auto *filterCombo = new QComboBox(&dialog);
    filterCombo->addItem(i18n("Linear (smooth)"), static_cast<int>(kaira::shared::TextureFilter::Linear));
    filterCombo->addItem(i18n("Nearest (pixel art)"), static_cast<int>(kaira::shared::TextureFilter::Nearest));
    const int currentFilterIdx = filterCombo->findData(static_cast<int>(m_project.textureFilter));
    filterCombo->setCurrentIndex(currentFilterIdx >= 0 ? currentFilterIdx : 0);
    form->addRow(i18n("Default Texture Filter"), filterCombo);

    auto *gravityLayout = new QHBoxLayout();
    auto *gravityXSpin = new QDoubleSpinBox(&dialog);
    gravityXSpin->setRange(-10000.0, 10000.0);
    gravityXSpin->setDecimals(2);
    gravityXSpin->setSingleStep(0.5);
    gravityXSpin->setSuffix(i18n(" m/s^2"));
    gravityXSpin->setValue(static_cast<double>(m_project.gravity.x));
    auto *gravityYSpin = new QDoubleSpinBox(&dialog);
    gravityYSpin->setRange(-10000.0, 10000.0);
    gravityYSpin->setDecimals(2);
    gravityYSpin->setSingleStep(0.5);
    gravityYSpin->setSuffix(i18n(" m/s^2"));
    gravityYSpin->setValue(static_cast<double>(m_project.gravity.y));
    gravityLayout->addWidget(gravityXSpin);
    gravityLayout->addWidget(gravityYSpin);
    form->addRow(i18n("Gravity (X / Y)"), gravityLayout);

    auto *scriptingModeCombo = new QComboBox(&dialog);
    scriptingModeCombo->addItem(i18n("Lua (kaira_runtime_runner)"), static_cast<int>(kaira::shared::ScriptingMode::Lua));
    scriptingModeCombo->addItem(i18n("C++20 (standalone executable, Lua disabled)"), static_cast<int>(kaira::shared::ScriptingMode::Cpp));
    scriptingModeCombo->addItem(i18n("Hybrid (C++20 + Lua)"), static_cast<int>(kaira::shared::ScriptingMode::Hybrid));
    const int currentModeIdx = scriptingModeCombo->findData(static_cast<int>(m_project.scriptingMode));
    scriptingModeCombo->setCurrentIndex(currentModeIdx >= 0 ? currentModeIdx : 0);
    form->addRow(i18n("Scripting Mode"), scriptingModeCombo);

    auto *buildDirEdit = new QLineEdit(QString::fromStdString(m_project.cppBuildDir), &dialog);
    buildDirEdit->setPlaceholderText(i18n("build/<build-type>"));
    form->addRow(i18n("C++ Build Directory"), buildDirEdit);

    auto *targetEdit = new QLineEdit(QString::fromStdString(m_project.cppTarget), &dialog);
    targetEdit->setPlaceholderText(i18n("Default CMake target"));
    form->addRow(i18n("C++ CMake Target"), targetEdit);

    auto *executableEdit = new QLineEdit(QString::fromStdString(m_project.cppExecutable), &dialog);
    executableEdit->setPlaceholderText(i18n("Auto-detect from target/project name"));
    form->addRow(i18n("C++ Executable Path"), executableEdit);

    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const kaira::shared::Project previousProject = m_project;
    const QString trimmedName = nameEdit->text().trimmed();
    if (!trimmedName.isEmpty()) {
        m_project.name = trimmedName.toStdString();
    }
    m_project.entryScene = entrySceneEdit->text().trimmed().toStdString();
    m_project.icon = iconEdit->text().trimmed().toStdString();
    m_project.textureFilter = static_cast<kaira::shared::TextureFilter>(filterCombo->currentData().toInt());
    m_project.gravity = {
        static_cast<float>(gravityXSpin->value()),
        static_cast<float>(gravityYSpin->value()),
    };
    m_project.scriptingMode = static_cast<kaira::shared::ScriptingMode>(scriptingModeCombo->currentData().toInt());
    m_project.cppBuildDir = buildDirEdit->text().trimmed().toStdString();
    m_project.cppTarget = targetEdit->text().trimmed().toStdString();
    m_project.cppExecutable = executableEdit->text().trimmed().toStdString();

    if (!saveProjectManifestToPath(m_projectPath)) {
        m_project = previousProject;
        return;
    }
    m_viewportWindow->setGravity(m_project.gravity);
    updateActionStates();
    updateWindowTitle();
}

void MainWindow::onOpenSettings()
{
    if (KConfigDialog::showDialog(QStringLiteral("settings"))) {
        return;
    }

    auto *dialog = new SettingsDialog(this);
    connect(dialog, &KConfigDialog::settingsChanged, this, &MainWindow::onSettingsChanged);
    connect(dialog, &SettingsDialog::checkForUpdatesRequested, this, &MainWindow::onCheckForUpdates);
    dialog->show();
}

void MainWindow::onCheckForUpdates()
{
    startUpdateCheck(true);
}

void MainWindow::setupUpdater()
{
    m_installInfo = updater::detectInstallInfo();
    m_updateChecker = new UpdateChecker(this);
    m_updateInstaller = new UpdateInstaller(this);

    connect(m_updateChecker, &UpdateChecker::updateAvailable, this, [this](const updater::ReleaseInfo &release, bool manual) {
        const QString versionStr = release.version.toString();
        if (!manual && KairaEditorSettings::skippedUpdateVersion() == versionStr) {
            return;
        }
        m_availableUpdate = release;
        showUpdateBanner(release);
        notifications::notifyUpdateAvailable(i18n("Kaira Update Available"), i18n("Kaira %1 is available.", versionStr));
    });

    connect(m_updateChecker, &UpdateChecker::upToDate, this, [this](bool manual) {
        if (manual) {
            KMessageBox::information(this, i18n("You are running the latest Kaira version (%1).", QStringLiteral(KAIRA_VERSION)), i18n("No Updates Available"));
        }
    });

    connect(m_updateChecker, &UpdateChecker::checkFailed, this, [this](const QString &errorMessage, bool manual) {
        if (m_outputWidget != nullptr) {
            m_outputWidget->appendMessage(errorMessage, OutputLogWidget::LogLevel::Warning);
        }
        if (manual) {
            KMessageBox::error(this, errorMessage, i18n("Update Check Failed"));
        }
    });

    connect(m_updateInstaller, &UpdateInstaller::quitRequested, this, []() {
        QCoreApplication::quit();
    });

    if (KairaEditorSettings::checkForUpdatesOnStartup()) {
        QTimer::singleShot(3000, this, [this]() {
            startUpdateCheck(false);
        });
    }
}

void MainWindow::startUpdateCheck(bool manual)
{
    if (m_updateChecker == nullptr || m_updateChecker->isChecking()) {
        return;
    }

    const qint64 nowEpoch = QDateTime::currentSecsSinceEpoch();
    if (!manual) {
        constexpr qint64 kCheckIntervalSeconds = 24 * 60 * 60;
        const qint64 lastEpoch = KairaEditorSettings::lastUpdateCheckEpoch().toLongLong();
        if (lastEpoch > 0 && (nowEpoch - lastEpoch) < kCheckIntervalSeconds) {
            return;
        }
    }

    KairaEditorSettings::setLastUpdateCheckEpoch(QString::number(nowEpoch));
    KairaEditorSettings::self()->save();

    m_updateChecker->checkForUpdates(KairaEditorSettings::updateChannel(), m_installInfo, manual);
}

void MainWindow::showUpdateBanner(const updater::ReleaseInfo &release)
{
    if (m_updateBanner == nullptr) {
        return;
    }

    const auto existingActions = m_updateBanner->actions();
    for (QAction *action : existingActions) {
        m_updateBanner->removeAction(action);
        action->deleteLater();
    }

    const QString versionStr = release.version.toString();
    const bool hasAsset = !release.assetName.isEmpty() && release.assetDownloadUrl.isValid();
    const bool canInstallInApp = m_installInfo.supportsInAppInstall() && hasAsset && release.checksumsDownloadUrl.isValid();

    if (canInstallInApp) {
        m_updateBanner->setText(i18n("Kaira %1 is available (current: %2).", versionStr, QStringLiteral(KAIRA_VERSION)));
        auto *installAction = new QAction(QIcon::fromTheme(QStringLiteral("system-software-update")), i18n("Install Update"), m_updateBanner);
        connect(installAction, &QAction::triggered, this, &MainWindow::startUpdateInstall);
        m_updateBanner->addAction(installAction);
    } else if (m_installInfo.kind == updater::InstallKind::Flatpak) {
        m_updateBanner->setText(i18n("Kaira %1 is available. Update via Flatpak (flatpak update).", versionStr));
    } else if (hasAsset) {
        m_updateBanner->setText(i18n("Kaira %1 is available for download (%2).", versionStr, release.assetName));
        auto *downloadAction = new QAction(QIcon::fromTheme(QStringLiteral("download")), i18n("Download Package"), m_updateBanner);
        connect(downloadAction, &QAction::triggered, this, [release]() {
            QDesktopServices::openUrl(release.assetDownloadUrl);
        });
        m_updateBanner->addAction(downloadAction);
    } else {
        m_updateBanner->setText(i18n("Kaira %1 is available (current: %2).", versionStr, QStringLiteral(KAIRA_VERSION)));
    }

    if (release.releasePageUrl.isValid()) {
        auto *notesAction = new QAction(QIcon::fromTheme(QStringLiteral("text-html")), i18n("Release Notes"), m_updateBanner);
        connect(notesAction, &QAction::triggered, this, [release]() {
            QDesktopServices::openUrl(release.releasePageUrl);
        });
        m_updateBanner->addAction(notesAction);
    }

    auto *skipAction = new QAction(i18n("Skip This Version"), m_updateBanner);
    connect(skipAction, &QAction::triggered, this, [this, versionStr]() {
        KairaEditorSettings::setSkippedUpdateVersion(versionStr);
        KairaEditorSettings::self()->save();
        m_updateBanner->animatedHide();
    });
    m_updateBanner->addAction(skipAction);

    m_updateBanner->animatedShow();
}

void MainWindow::startUpdateInstall()
{
    if (m_updateInstaller == nullptr || m_updateInstaller->isBusy()) {
        return;
    }

    auto *progress = new QProgressDialog(i18n("Preparing update..."), i18n("Cancel"), 0, 100, this);
    progress->setWindowTitle(i18n("Updating Kaira"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setMinimumDuration(0);
    progress->show();

    const QPointer<QProgressDialog> progressPtr(progress);
    auto connStatus = std::make_shared<QMetaObject::Connection>();
    auto connProgress = std::make_shared<QMetaObject::Connection>();
    auto connReady = std::make_shared<QMetaObject::Connection>();
    auto connFinished = std::make_shared<QMetaObject::Connection>();
    auto connFailed = std::make_shared<QMetaObject::Connection>();

    auto cleanup = [progressPtr, connStatus, connProgress, connReady, connFinished, connFailed]() {
        QObject::disconnect(*connStatus);
        QObject::disconnect(*connProgress);
        QObject::disconnect(*connReady);
        QObject::disconnect(*connFinished);
        QObject::disconnect(*connFailed);
        if (progressPtr) {
            progressPtr->hide();
            progressPtr->deleteLater();
        }
    };

    connect(progress, &QProgressDialog::canceled, this, [this, cleanup]() {
        m_updateInstaller->cancel();
        cleanup();
    });

    *connStatus = connect(m_updateInstaller, &UpdateInstaller::statusChanged, this, [progressPtr](const QString &msg) {
        if (progressPtr) {
            progressPtr->setLabelText(msg);
        }
    });

    *connProgress = connect(m_updateInstaller, &UpdateInstaller::progressChanged, this, [progressPtr](int percent) {
        if (progressPtr) {
            progressPtr->setValue(percent);
        }
    });

    *connReady = connect(m_updateInstaller, &UpdateInstaller::readyToApply, this, [this, progressPtr, cleanup](const QString &) {
        if (progressPtr) {
            progressPtr->hide();
        }
        if (!maybeSaveChanges()) {
            m_updateInstaller->cancel();
            cleanup();
            return;
        }
        if (progressPtr) {
            progressPtr->setCancelButton(nullptr);
            progressPtr->setRange(0, 0);
            progressPtr->setLabelText(i18n("Applying update..."));
            progressPtr->show();
        }
        m_updateInstaller->applyDownloadedUpdate();
    });

    *connFinished =
        connect(m_updateInstaller, &UpdateInstaller::installFinished, this, [this, cleanup](bool success, bool relaunchRequested, const QString &message) {
            cleanup();
            if (!success) {
                if (!message.isEmpty()) {
                    KMessageBox::information(this, message, i18n("Update"));
                }
                return;
            }
            if (relaunchRequested) {
                const auto answer = KMessageBox::questionTwoActions(this,
                                                                    i18n("%1 Restart Kaira now to use the new version?", message),
                                                                    i18n("Update Installed"),
                                                                    KGuiItem(i18n("Restart Now"), QStringLiteral("system-reboot")),
                                                                    KGuiItem(i18n("Later")));
                if (answer == KMessageBox::PrimaryAction) {
                    QProcess::startDetached(QCoreApplication::applicationFilePath(), {});
                    QCoreApplication::quit();
                }
            } else if (!message.isEmpty()) {
                KMessageBox::information(this, message, i18n("Update"));
            }
        });

    *connFailed = connect(m_updateInstaller, &UpdateInstaller::failed, this, [this, cleanup](const QString &errorMessage) {
        cleanup();
        KMessageBox::error(this, errorMessage, i18n("Update Failed"));
    });

    m_updateInstaller->startDownload(m_availableUpdate, m_installInfo);
}

void MainWindow::onSettingsChanged()
{
    applySettings();
}

void MainWindow::applySettings()
{
    if (m_autoSaveTimer != nullptr) {
        if (KairaEditorSettings::autoSaveEnabled()) {
            const int intervalMs = KairaEditorSettings::autoSaveIntervalMinutes() * 60 * 1000;
            m_autoSaveTimer->start(intervalMs);
        } else {
            m_autoSaveTimer->stop();
        }
    }
    applyCollisionDebugSettings();
}

void MainWindow::applyCollisionDebugSettings()
{
    if (m_debugShowCollisionsAction != nullptr) {
        m_debugShowCollisionsAction->setChecked(KairaEditorSettings::showCollisionsInViewport());
    }
    if (m_debugVisibleCollisionsOnRunAction != nullptr) {
        m_debugVisibleCollisionsOnRunAction->setChecked(KairaEditorSettings::runWithVisibleCollisions());
    }
    if (m_viewportWindow == nullptr) {
        return;
    }

    auto toVec4 = [](const QColor &color) {
        return kaira::shared::Vec4{
            static_cast<float>(color.redF()),
            static_cast<float>(color.greenF()),
            static_cast<float>(color.blueF()),
            static_cast<float>(color.alphaF()),
        };
    };

    kaira::runtime::CollisionDebugOptions options;
    options.enabled = KairaEditorSettings::showCollisionsInViewport();
    options.drawFill = KairaEditorSettings::collisionDrawFill();
    options.fillAlpha = static_cast<float>(KairaEditorSettings::collisionFillAlpha());
    options.staticBodyColor = toVec4(KairaEditorSettings::collisionColorStatic());
    options.dynamicBodyColor = toVec4(KairaEditorSettings::collisionColorDynamic());
    options.kinematicBodyColor = toVec4(KairaEditorSettings::collisionColorKinematic());
    options.triggerColor = toVec4(KairaEditorSettings::collisionColorTrigger());
    options.tilemapColor = toVec4(KairaEditorSettings::collisionColorTilemap());
    m_viewportWindow->setCollisionDebugOptions(options);
}

void MainWindow::updateActionStates()
{
    const bool isRunning = m_runnerProcess != nullptr && m_runnerProcess->state() != QProcess::NotRunning;
    const bool isBuilding = m_projectBuilder != nullptr && m_projectBuilder->isBuilding();
    const bool hasOpenScript = m_scriptEditor != nullptr && !m_scriptEditor->currentFilePath().isEmpty();

    if (m_saveAction != nullptr) {
        m_saveAction->setEnabled(m_hasProject || hasOpenScript);
    }
    if (m_saveAllAction != nullptr) {
        m_saveAllAction->setEnabled(m_hasProject || hasOpenScript);
    }
    if (m_saveAsAction != nullptr) {
        m_saveAsAction->setEnabled(m_hasProject);
    }
    if (m_buildProjectAction != nullptr) {
        const bool cpp = isCppProject();
        m_buildProjectAction->setVisible(cpp);
        m_buildProjectAction->setEnabled(cpp && !isBuilding);
    }
    if (m_debugVisibleCollisionsOnRunAction != nullptr) {
        m_debugVisibleCollisionsOnRunAction->setEnabled(!isCppProject());
    }
    if (m_fileSystemWidget != nullptr) {
        m_fileSystemWidget->setCppEnabled(isCppProject());
    }
    if (m_exportProjectAction != nullptr) {
        m_exportProjectAction->setEnabled(m_hasProject);
    }
    if (m_runAssetPipelineAction != nullptr) {
        m_runAssetPipelineAction->setEnabled(m_hasProject);
    }
    if (m_projectSettingsAction != nullptr) {
        m_projectSettingsAction->setEnabled(m_hasProject);
    }
    if (m_closeProjectAction != nullptr) {
        m_closeProjectAction->setEnabled(m_hasProject);
    }
    if (m_newSceneAction != nullptr) {
        m_newSceneAction->setEnabled(m_hasProject);
    }
    if (m_openSceneAction != nullptr) {
        m_openSceneAction->setEnabled(m_hasProject);
    }
    if (m_saveSceneAction != nullptr) {
        m_saveSceneAction->setEnabled(m_hasProject);
    }
    if (m_saveSceneAsAction != nullptr) {
        m_saveSceneAsAction->setEnabled(m_hasProject);
    }
    if (m_playAction != nullptr) {
        m_playAction->setEnabled(m_hasProject && !isRunning && !isBuilding);
    }
    if (m_playSceneAction != nullptr) {
        m_playSceneAction->setEnabled(m_hasProject && !isCppProject() && !isRunning && !isBuilding);
    }
    if (m_stopAction != nullptr) {
        m_stopAction->setEnabled(isRunning);
    }
}

void MainWindow::updateWindowTitle()
{
    const bool hasUnsavedScripts = m_scriptEditor != nullptr && m_scriptEditor->hasModifiedFiles();
    const bool modified = m_projectDirty || hasAnyDirtySceneTab() || hasUnsavedScripts;

    if (!m_hasProject) {
        setWindowTitle(modified ? i18n("Kaira[*]") : i18n("Kaira"));
        setWindowModified(modified);
        return;
    }

    const QString projectName = QString::fromStdString(m_project.name);
    const QString sceneName = QString::fromStdString(m_scene.name);
    if (!sceneName.isEmpty()) {
        setWindowTitle(i18n("%1 - %2 - Kaira[*]", projectName, sceneName));
    } else {
        setWindowTitle(i18n("%1 - Kaira[*]", projectName));
    }
    setWindowModified(modified);
}
