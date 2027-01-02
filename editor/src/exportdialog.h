// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "exporttemplatedownloader.h"
#include "projectexporter.h"

#include <kaira/shared/project.hpp>

#include <KPageDialog>

#include <QList>
#include <QString>
#include <QStringList>

class KMessageWidget;
class KPageWidgetItem;
class KUrlRequester;
class QAction;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QWidget;

struct ExportDialogResult {
    exporter::ExportTarget target = exporter::ExportTarget::Linux;
    exporter::ExportMode mode = exporter::ExportMode::Standalone;
    QString outputPath;
    QString runnerPath;
    QString executableName;
    QString iconPath;
    QStringList extraExcludes;
    bool cookAssets = true;
    bool validateProject = true;
    bool runAfterExport = false;
    bool embedIcon = true;
};

class ExportDialog : public KPageDialog
{
    Q_OBJECT

public:
    ExportDialog(const QString &projectDir,
                 const kaira::shared::Project &project,
                 const QString &defaultRunnerPath,
                 const QString &cppExecutablePath,
                 QWidget *parent = nullptr);

    ExportDialogResult result() const;

protected:
    void accept() override;

private:
    struct TargetPage {
        exporter::ExportTarget target = exporter::ExportTarget::Linux;
        KPageWidgetItem *pageItem = nullptr;
        KUrlRequester *outputRequester = nullptr;
        QComboBox *executableSourceCombo = nullptr;
        KUrlRequester *runnerRequester = nullptr;
        KMessageWidget *runnerWarningWidget = nullptr;
        QAction *downloadRunnerAction = nullptr;
        QWidget *downloadProgressRow = nullptr;
        QProgressBar *downloadProgressBar = nullptr;
        QPushButton *cancelDownloadButton = nullptr;
        QCheckBox *embedIconCheck = nullptr;
        KUrlRequester *iconRequester = nullptr;
        QCheckBox *cookCheck = nullptr;
        QCheckBox *validateCheck = nullptr;
        QCheckBox *runAfterExportCheck = nullptr;
        QListWidget *excludeList = nullptr;
        QLineEdit *excludeInput = nullptr;
        QPushButton *addExcludeButton = nullptr;
        QPushButton *removeExcludeButton = nullptr;
    };

    void setupUi();
    TargetPage createTargetPage(exporter::ExportTarget target);
    void loadSettings();
    void saveSettings() const;
    void updateRunnerWarning(TargetPage &page);
    void updateRunAfterExportState(TargetPage &page);
    void startRunnerDownload(int pageIndex);
    void setDownloadUiActive(TargetPage &page, bool active);
    void setAllDownloadActionsEnabled(bool enabled);
    TargetPage *currentTargetPage();
    const TargetPage *currentTargetPage() const;
    QString configGroupName() const;
    QString defaultRunnerForTarget(exporter::ExportTarget target) const;
    QString selectedRunnerPath(const TargetPage &page) const;
    QString normalizedOutputPath(const TargetPage &page) const;
    QStringList currentExcludes(const TargetPage &page) const;
    bool isCppProject() const;

    QString m_projectDir;
    kaira::shared::Project m_project;
    QString m_defaultRunnerPath;
    QString m_cppExecutablePath;

    QList<TargetPage> m_pages;
    ExportTemplateDownloader *m_downloader = nullptr;
    int m_downloadingPageIndex = -1;
    ExportDialogResult m_result;
};
