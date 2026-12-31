// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/project.hpp>

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

class OutputLogWidget;

struct ProjectBuildOptions {
    QString buildType = QStringLiteral("Debug");
    QString cmakePath;
    QString kairaSourceDir;
    QString cCompilerPath;
    QString cppCompilerPath;
    QString targetName;
};

class ProjectBuilder : public QObject
{
    Q_OBJECT

public:
    explicit ProjectBuilder(OutputLogWidget *outputLog, QObject *parent = nullptr);
    ~ProjectBuilder() override;

    bool isBuilding() const;
    void build(const QString &projectDir, const kaira::shared::Project &project, const ProjectBuildOptions &options);
    void cancel();

    static QString buildDirForProject(const QString &projectDir, const kaira::shared::Project &project, const QString &buildType);
    static QStringList configureArguments(const QString &projectDir, const QString &buildDir, const ProjectBuildOptions &options);
    static QStringList buildArguments(const QString &buildDir, const QString &buildType, const QString &targetName);
    static QString findExecutable(const QString &projectDir, const QString &buildDir, const kaira::shared::Project &project, const QString &buildType);
    static bool needsRebuild(const QString &projectDir, const QString &buildDir, const QString &executablePath);
    static QString resolveCMakeExecutable(const QString &configuredPath);
    static QString sanitizeTargetName(const QString &projectName);
    static QString executableSuffix();

Q_SIGNALS:
    void buildStarted();
    void buildFinished(bool success, const QString &executablePath, const QString &summary);

private:
    enum class Stage {
        Idle,
        Configuring,
        Building,
    };

    void startConfigure();
    void startCompile();
    void finishBuild(bool success, const QString &executablePath, const QString &summary);
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleProcessError(QProcess::ProcessError error);

    OutputLogWidget *m_outputLog = nullptr;
    QProcess *m_process = nullptr;
    Stage m_stage = Stage::Idle;
    bool m_cancelled = false;

    QString m_projectDir;
    QString m_buildDir;
    QString m_cmakeExecutable;
    kaira::shared::Project m_project;
    ProjectBuildOptions m_options;
};
