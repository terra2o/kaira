// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <KConfigDialog>
#include <QList>

class QComboBox;
class QWidget;

namespace KTextEditor
{
class ConfigPage;
}

class SettingsDialog : public KConfigDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);

Q_SIGNALS:
    void checkForUpdatesRequested();

protected Q_SLOTS:
    void updateSettings() override;
    void updateWidgetsDefault() override;

protected:
    bool hasChanged() override;

private:
    QWidget *createGeneralPage();
    QWidget *createPathsPage();
    QWidget *createBuildPage();
    QWidget *createViewportPage();
    QWidget *createDebugPage();
    QWidget *createUpdatesPage();
    void addTextEditorPages();

    QList<KTextEditor::ConfigPage *> m_editorConfigPages;
    QComboBox *m_updateChannelCombo = nullptr;
    bool m_editorConfigChanged = false;
    bool m_updateChannelChanged = false;
};
