// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingsdialog.h"
#include "kairaeditorsettings.h"

#include <KLocalizedString>
#include <KTextEditor/ConfigPage>
#include <KTextEditor/Editor>
#include <KUrlRequester>

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QIcon>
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
    addPage(createViewportPage(), i18n("Viewport"), QStringLiteral("view-grid"), i18n("Viewport navigation settings"));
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
    KConfigDialog::updateSettings();
    for (KTextEditor::ConfigPage *configPage : std::as_const(m_editorConfigPages)) {
        configPage->apply();
    }
    m_editorConfigChanged = false;
}

void SettingsDialog::updateWidgetsDefault()
{
    KConfigDialog::updateWidgetsDefault();
    for (KTextEditor::ConfigPage *configPage : std::as_const(m_editorConfigPages)) {
        configPage->defaults();
    }
}

bool SettingsDialog::hasChanged()
{
    return KConfigDialog::hasChanged() || m_editorConfigChanged;
}
