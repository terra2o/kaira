// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "projectexporter.h"

#include <kaira/shared/project.hpp>

#include <QDialog>
#include <QString>
#include <QStringList>

class KUrlRequester;
class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;

struct ExportDialogResult {
    exporter::ExportMode mode = exporter::ExportMode::Standalone;
    QString outputPath;
    QString runnerPath;
    QString executableName;
    QStringList extraExcludes;
    bool cookAssets = true;
    bool validateProject = true;
    bool runAfterExport = false;
};

class ExportDialog : public QDialog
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
    void setupUi();
    void loadSettings();
    void saveSettings() const;
    void updateModeUi();
    void updateRunAfterExportState();
    void updateRunnerWarning();
    QString configGroupName() const;
    QString normalizedOutputPath() const;
    QString selectedRunnerPath() const;
    QStringList currentExcludes() const;
    bool isCppProject() const;

    QString m_projectDir;
    kaira::shared::Project m_project;
    QString m_defaultRunnerPath;
    QString m_cppExecutablePath;

    QRadioButton *m_standaloneRadio = nullptr;
    QRadioButton *m_archiveRadio = nullptr;
    KUrlRequester *m_outputRequester = nullptr;

    QGroupBox *m_executableGroup = nullptr;
    QComboBox *m_executableSourceCombo = nullptr;
    KUrlRequester *m_runnerRequester = nullptr;
    QLabel *m_runnerWarningLabel = nullptr;

    QCheckBox *m_cookCheck = nullptr;
    QCheckBox *m_validateCheck = nullptr;
    QCheckBox *m_runAfterExportCheck = nullptr;

    QListWidget *m_excludeList = nullptr;
    QLineEdit *m_excludeInput = nullptr;
    QPushButton *m_addExcludeButton = nullptr;
    QPushButton *m_removeExcludeButton = nullptr;

    QString m_lastArchivePath;
    QString m_lastStandaloneDir;
    ExportDialogResult m_result;
};
