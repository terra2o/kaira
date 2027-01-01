// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingsdialog.h"
#include "kairaeditorsettings.h"
#include "updateversion.h"

#include <KColorButton>
#include <KLocalizedString>
#include <KTextEditor/ConfigPage>
#include <KTextEditor/Editor>
#include <KUrlRequester>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

SettingsDialog::SettingsDialog(QWidget *parent)
    : KConfigDialog(parent, QStringLiteral("settings"), KairaEditorSettings::self())
{
    setFaceType(KPageDialog::List);

    addPage(createGeneralPage(), i18n("General"), QStringLiteral("preferences-system"), i18n("General editor preferences"));
    addPage(createPathsPage(), i18n("Paths"), QStringLiteral("folder"), i18n("External tool paths"));
    addPage(createBuildPage(), i18n("Build"), QStringLiteral("run-build"), i18n("C++ project build settings"));
    addPage(createViewportPage(), i18n("Viewport"), QStringLiteral("view-grid"), i18n("Viewport navigation settings"));
    addPage(createDebugPage(), i18n("Debug"), QStringLiteral("debug-run"), i18n("Collision debug visualization settings"));
    addPage(createUpdatesPage(), i18n("Updates"), QStringLiteral("system-software-update"), i18n("Update check and channel settings"));
    addTextEditorPages();
}

QWidget *SettingsDialog::createGeneralPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QFormLayout(page);

    auto *autoSaveCheck = new QCheckBox(i18n("Enable automatic saving"), page);
    autoSaveCheck->setObjectName(QStringLiteral("kcfg_AutoSaveEnabled"));
    layout->addRow(QString(), autoSaveCheck);

    auto *intervalSpin = new QSpinBox(page);
    intervalSpin->setObjectName(QStringLiteral("kcfg_AutoSaveIntervalMinutes"));
    intervalSpin->setRange(1, 60);
    intervalSpin->setSuffix(i18n(" min"));
    intervalSpin->setEnabled(KairaEditorSettings::autoSaveEnabled());
    connect(autoSaveCheck, &QCheckBox::toggled, intervalSpin, &QSpinBox::setEnabled);
    layout->addRow(i18n("Auto-save interval:"), intervalSpin);

    return page;
}

QWidget *SettingsDialog::createPathsPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QFormLayout(page);

    auto *runnerRequester = new KUrlRequester(page);
    runnerRequester->setObjectName(QStringLiteral("kcfg_RuntimeRunnerPath"));
    runnerRequester->setMode(KFile::File | KFile::ExistingOnly | KFile::LocalOnly);
    runnerRequester->setPlaceholderText(i18n("Auto-detect kaira_runtime_runner"));
    layout->addRow(i18n("Runtime runner:"), runnerRequester);

    auto *kairaSourceRequester = new KUrlRequester(page);
    kairaSourceRequester->setObjectName(QStringLiteral("kcfg_KairaSourcePath"));
    kairaSourceRequester->setMode(KFile::Directory | KFile::ExistingOnly | KFile::LocalOnly);
    kairaSourceRequester->setPlaceholderText(i18n("Auto-detect Kaira source directory"));
    layout->addRow(i18n("Kaira source directory:"), kairaSourceRequester);

    return page;
}

QWidget *SettingsDialog::createBuildPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QFormLayout(page);

    auto *buildTypeCombo = new QComboBox(page);
    buildTypeCombo->setObjectName(QStringLiteral("kcfg_DefaultBuildType"));
    buildTypeCombo->setEditable(false);
    buildTypeCombo->addItem(QStringLiteral("Debug"));
    buildTypeCombo->addItem(QStringLiteral("Release"));
    buildTypeCombo->addItem(QStringLiteral("RelWithDebInfo"));
    buildTypeCombo->setProperty("kcfg_property", QByteArray("currentText"));
    layout->addRow(i18n("Build type:"), buildTypeCombo);

    auto *cmakeRequester = new KUrlRequester(page);
    cmakeRequester->setObjectName(QStringLiteral("kcfg_CMakePath"));
    cmakeRequester->setMode(KFile::File | KFile::ExistingOnly | KFile::LocalOnly);
    cmakeRequester->setPlaceholderText(i18n("Auto-detect cmake from PATH"));
    layout->addRow(i18n("CMake executable:"), cmakeRequester);

    auto *cCompilerRequester = new KUrlRequester(page);
    cCompilerRequester->setObjectName(QStringLiteral("kcfg_CCompilerPath"));
    cCompilerRequester->setMode(KFile::File | KFile::ExistingOnly | KFile::LocalOnly);
    cCompilerRequester->setPlaceholderText(i18n("Use CMake default"));
    layout->addRow(i18n("C compiler:"), cCompilerRequester);

    auto *cppCompilerRequester = new KUrlRequester(page);
    cppCompilerRequester->setObjectName(QStringLiteral("kcfg_CppCompilerPath"));
    cppCompilerRequester->setMode(KFile::File | KFile::ExistingOnly | KFile::LocalOnly);
    cppCompilerRequester->setPlaceholderText(i18n("Use CMake default"));
    layout->addRow(i18n("C++ compiler:"), cppCompilerRequester);

    return page;
}

QWidget *SettingsDialog::createViewportPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QFormLayout(page);

    auto *zoomStepSpin = new QDoubleSpinBox(page);
    zoomStepSpin->setObjectName(QStringLiteral("kcfg_ZoomStep"));
    zoomStepSpin->setRange(1.01, 2.0);
    zoomStepSpin->setSingleStep(0.05);
    zoomStepSpin->setDecimals(2);
    layout->addRow(i18n("Zoom step:"), zoomStepSpin);

    return page;
}

QWidget *SettingsDialog::createDebugPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QFormLayout(page);

    auto *showInViewportCheck = new QCheckBox(i18n("Show collisions in viewport"), page);
    showInViewportCheck->setObjectName(QStringLiteral("kcfg_ShowCollisionsInViewport"));
    layout->addRow(QString(), showInViewportCheck);

    auto *runVisibleCheck = new QCheckBox(i18n("Visible collisions on run"), page);
    runVisibleCheck->setObjectName(QStringLiteral("kcfg_RunWithVisibleCollisions"));
    layout->addRow(QString(), runVisibleCheck);

    auto *drawFillCheck = new QCheckBox(i18n("Fill collision shapes"), page);
    drawFillCheck->setObjectName(QStringLiteral("kcfg_CollisionDrawFill"));
    layout->addRow(QString(), drawFillCheck);

    auto *fillAlphaSpin = new QDoubleSpinBox(page);
    fillAlphaSpin->setObjectName(QStringLiteral("kcfg_CollisionFillAlpha"));
    fillAlphaSpin->setRange(0.0, 1.0);
    fillAlphaSpin->setSingleStep(0.05);
    fillAlphaSpin->setDecimals(2);
    fillAlphaSpin->setEnabled(KairaEditorSettings::collisionDrawFill());
    connect(drawFillCheck, &QCheckBox::toggled, fillAlphaSpin, &QDoubleSpinBox::setEnabled);
    layout->addRow(i18n("Fill opacity:"), fillAlphaSpin);

    auto addColorRow = [page, layout](const QString &label, const QString &objectName) {
        auto *button = new KColorButton(page);
        button->setObjectName(objectName);
        layout->addRow(label, button);
    };
    addColorRow(i18n("Static bodies:"), QStringLiteral("kcfg_CollisionColorStatic"));
    addColorRow(i18n("Dynamic bodies:"), QStringLiteral("kcfg_CollisionColorDynamic"));
    addColorRow(i18n("Kinematic bodies:"), QStringLiteral("kcfg_CollisionColorKinematic"));
    addColorRow(i18n("Triggers/sensors:"), QStringLiteral("kcfg_CollisionColorTrigger"));
    addColorRow(i18n("Tilemap collisions:"), QStringLiteral("kcfg_CollisionColorTilemap"));

    return page;
}

QWidget *SettingsDialog::createUpdatesPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QFormLayout(page);

    auto *versionLabel = new QLabel(QStringLiteral(KAIRA_VERSION), page);
    layout->addRow(i18n("Current version:"), versionLabel);

    const updater::InstallInfo installInfo = updater::detectInstallInfo();
    auto *installLabel = new QLabel(installInfo.displayName(), page);
    layout->addRow(i18n("Install type:"), installLabel);

    auto *startupCheck = new QCheckBox(i18n("Check for updates on startup"), page);
    startupCheck->setObjectName(QStringLiteral("kcfg_CheckForUpdatesOnStartup"));
    layout->addRow(QString(), startupCheck);

    m_updateChannelCombo = new QComboBox(page);
    m_updateChannelCombo->setEditable(false);
    m_updateChannelCombo->addItem(i18n("Dev (pre-releases)"), QStringLiteral("dev"));
    m_updateChannelCombo->addItem(i18n("Stable"), QStringLiteral("stable"));
    const int channelIndex = m_updateChannelCombo->findData(KairaEditorSettings::updateChannel().toLower());
    m_updateChannelCombo->setCurrentIndex(channelIndex >= 0 ? channelIndex : 0);
    connect(m_updateChannelCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        const QString selected = m_updateChannelCombo->currentData().toString();
        m_updateChannelChanged = (selected != KairaEditorSettings::updateChannel().toLower());
        updateButtons();
    });
    layout->addRow(i18n("Update channel:"), m_updateChannelCombo);

    auto *checkNowButton = new QPushButton(QIcon::fromTheme(QStringLiteral("system-software-update")), i18n("Check Now"), page);
    connect(checkNowButton, &QPushButton::clicked, this, [this]() {
        Q_EMIT checkForUpdatesRequested();
    });
    layout->addRow(QString(), checkNowButton);

    return page;
}

void SettingsDialog::addTextEditorPages()
{
    auto *editor = KTextEditor::Editor::instance();
    if (editor == nullptr) {
        return;
    }

    const int pageCount = editor->configPages();
    if (pageCount <= 0) {
        return;
    }

    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *tabs = new QTabWidget(container);
    for (int i = 0; i < pageCount; ++i) {
        KTextEditor::ConfigPage *configPage = editor->configPage(i, tabs);
        if (configPage == nullptr) {
            continue;
        }
        m_editorConfigPages.append(configPage);
        tabs->addTab(configPage, configPage->icon(), configPage->name());
        connect(configPage, &KTextEditor::ConfigPage::changed, this, [this]() {
            m_editorConfigChanged = true;
            updateButtons();
        });
    }

    layout->addWidget(tabs);
    addPage(container, i18n("Script Editor"), QStringLiteral("document-edit"), i18n("Built-in script editor settings"));
}

void SettingsDialog::updateSettings()
{
    if (m_updateChannelCombo != nullptr) {
        KairaEditorSettings::setUpdateChannel(m_updateChannelCombo->currentData().toString());
        KairaEditorSettings::self()->save();
    }
    KConfigDialog::updateSettings();
    for (KTextEditor::ConfigPage *configPage : std::as_const(m_editorConfigPages)) {
        configPage->apply();
    }
    m_editorConfigChanged = false;
    m_updateChannelChanged = false;
}

void SettingsDialog::updateWidgetsDefault()
{
    KConfigDialog::updateWidgetsDefault();
    if (m_updateChannelCombo != nullptr) {
        const int defaultIndex = m_updateChannelCombo->findData(QStringLiteral("dev"));
        m_updateChannelCombo->setCurrentIndex(defaultIndex >= 0 ? defaultIndex : 0);
        m_updateChannelChanged = (m_updateChannelCombo->currentData().toString() != KairaEditorSettings::updateChannel().toLower());
    }
    for (KTextEditor::ConfigPage *configPage : std::as_const(m_editorConfigPages)) {
        configPage->defaults();
    }
}

bool SettingsDialog::hasChanged()
{
    return KConfigDialog::hasChanged() || m_editorConfigChanged || m_updateChannelChanged;
}
