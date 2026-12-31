// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <KConfigDialog>
#include <QList>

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
    void addTextEditorPages();

    QList<KTextEditor::ConfigPage *> m_editorConfigPages;
    bool m_editorConfigChanged = false;
};
