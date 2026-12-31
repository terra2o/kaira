// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "projectbuilder.h"

#include "notifications.h"
#include "outputlogwidget.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

namespace
{

bool isCppBuildInputFile(const QFileInfo &info)
{
    const QString fileName = info.fileName();
    if (fileName.compare(QStringLiteral("CMakeLists.txt"), Qt::CaseInsensitive) == 0) {
        return true;
    }

    static const QStringList kExtensions = {
        QStringLiteral("cpp"),
        QStringLiteral("cc"),
        QStringLiteral("cxx"),
        QStringLiteral("c"),
        QStringLiteral("hpp"),
        QStringLiteral("hxx"),
        QStringLiteral("hh"),
        QStringLiteral("h"),
        QStringLiteral("cmake"),
    };
    return kExtensions.contains(info.suffix().toLower());
}

bool isInsideDirectory(const QString &filePath, const QString &dirPath)
{
    if (dirPath.isEmpty()) {
        return false;
    }
    const QString cleanFile = QDir::cleanPath(filePath);
    const QString cleanDir = QDir::cleanPath(dirPath);
    if (cleanFile == cleanDir) {
        return true;
    }
    const QString prefix = cleanDir.endsWith(QLatin1Char('/')) ? cleanDir : (cleanDir + QLatin1Char('/'));
    return cleanFile.startsWith(prefix);
}

QString normalizeBuildType(const QString &buildType)
{
    const QString trimmed = buildType.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("Debug") : trimmed;
}

} // namespace

ProjectBuilder::ProjectBuilder(OutputLogWidget *outputLog, QObject *parent)
    : QObject(parent)
    , m_outputLog(outputLog)
    , m_process(new QProcess(this))
{
    m_process->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, [this]() {
        if (m_outputLog != nullptr) {
            m_outputLog->appendProcessOutput(QString::fromLocal8Bit(m_process->readAllStandardOutput()), false);
        }
    });
    connect(m_process, &QProcess::readyReadStandardError, this, [this]() {
        if (m_outputLog != nullptr) {
            m_outputLog->appendProcessOutput(QString::fromLocal8Bit(m_process->readAllStandardError()), true);
        }
    });
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &ProjectBuilder::handleProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &ProjectBuilder::handleProcessError);
}

ProjectBuilder::~ProjectBuilder()
{
    if (m_process != nullptr && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        if (!m_process->waitForFinished(2000)) {
            m_process->kill();
            m_process->waitForFinished(1000);
        }
    }
}

bool ProjectBuilder::isBuilding() const
{
    return m_stage != Stage::Idle;
}

void ProjectBuilder::build(const QString &projectDir, const kaira::shared::Project &project, const ProjectBuildOptions &options)
{
    if (isBuilding()) {
        return;
    }

    m_projectDir = QFileInfo(projectDir).absoluteFilePath();
    m_project = project;
    m_options = options;
    m_options.buildType = normalizeBuildType(options.buildType);
    if (m_options.targetName.isEmpty() && !project.cppTarget.empty()) {
        m_options.targetName = QString::fromStdString(project.cppTarget);
    }
    m_buildDir = buildDirForProject(m_projectDir, m_project, m_options.buildType);
    m_cmakeExecutable = resolveCMakeExecutable(m_options.cmakePath);
    m_cancelled = false;

    if (m_cmakeExecutable.isEmpty()) {
        const QString msg = i18n("Could not find CMake. Install CMake or set its path in Settings -> Build.");
        if (m_outputLog != nullptr) {
            m_outputLog->appendMessage(msg, OutputLogWidget::LogLevel::Error);
        }
        notifications::notifyError(i18n("Build Failed"), msg);
        Q_EMIT buildFinished(false, QString(), msg);
        return;
    }

    if (!QFileInfo::exists(QDir(m_projectDir).filePath(QStringLiteral("CMakeLists.txt")))) {
        const QString msg = i18n("No CMakeLists.txt found in %1.", m_projectDir);
        if (m_outputLog != nullptr) {
            m_outputLog->appendMessage(msg, OutputLogWidget::LogLevel::Error);
        }
        notifications::notifyError(i18n("Build Failed"), msg);
        Q_EMIT buildFinished(false, QString(), msg);
        return;
    }

    m_stage = Stage::Configuring;
    Q_EMIT buildStarted();
    startConfigure();
}

void ProjectBuilder::cancel()
{
    if (!isBuilding()) {
        return;
    }

    m_cancelled = true;
    if (m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
    }
    if (m_outputLog != nullptr) {
        m_outputLog->appendMessage(i18n("Cancelling build..."), OutputLogWidget::LogLevel::Warning);
    }
}

QString ProjectBuilder::buildDirForProject(const QString &projectDir, const kaira::shared::Project &project, const QString &buildType)
{
    const QString baseDir = QDir::cleanPath(projectDir);
    if (!project.cppBuildDir.empty()) {
        const QString configured = QString::fromStdString(project.cppBuildDir);
        return QFileInfo(configured).isAbsolute() ? QDir::cleanPath(configured) : QDir(baseDir).filePath(configured);
    }

    const QString typeFolder = normalizeBuildType(buildType).toLower();
    return QDir(baseDir).filePath(QStringLiteral("build/") + typeFolder);
}

QStringList ProjectBuilder::configureArguments(const QString &projectDir, const QString &buildDir, const ProjectBuildOptions &options)
{
    const QString buildType = normalizeBuildType(options.buildType);
    QStringList args = {
        QStringLiteral("-S"),
        QDir::cleanPath(projectDir),
        QStringLiteral("-B"),
        QDir::cleanPath(buildDir),
        QStringLiteral("-DCMAKE_BUILD_TYPE=") + buildType,
    };

    if (!options.kairaSourceDir.trimmed().isEmpty()) {
        args.append(QStringLiteral("-DKAIRA_SOURCE_DIR=") + QDir::cleanPath(options.kairaSourceDir.trimmed()));
    }
    if (!options.cCompilerPath.trimmed().isEmpty()) {
        args.append(QStringLiteral("-DCMAKE_C_COMPILER=") + options.cCompilerPath.trimmed());
    }
    if (!options.cppCompilerPath.trimmed().isEmpty()) {
        args.append(QStringLiteral("-DCMAKE_CXX_COMPILER=") + options.cppCompilerPath.trimmed());
    }

    return args;
}

QStringList ProjectBuilder::buildArguments(const QString &buildDir, const QString &buildType, const QString &targetName)
{
    QStringList args = {
        QStringLiteral("--build"),
        QDir::cleanPath(buildDir),
        QStringLiteral("--config"),
        normalizeBuildType(buildType),
    };

    if (!targetName.trimmed().isEmpty()) {
        args.append(QStringLiteral("--target"));
        args.append(targetName.trimmed());
    }

    args.append(QStringLiteral("--parallel"));
    return args;
}

QString ProjectBuilder::findExecutable(const QString &projectDir, const QString &buildDir, const kaira::shared::Project &project, const QString &buildType)
{
    const QString suffix = executableSuffix();
    const QString normalizedType = normalizeBuildType(buildType);

    auto checkCandidate = [](const QString &path) -> QString {
        const QFileInfo info(path);
        if (info.exists() && info.isFile() && info.isExecutable()) {
            return info.absoluteFilePath();
        }
        return {};
    };

    if (!project.cppExecutable.empty()) {
        const QString configured = QString::fromStdString(project.cppExecutable);
        if (QFileInfo(configured).isAbsolute()) {
            return checkCandidate(configured);
        }

        const QStringList explicitCandidates = {
            QDir(buildDir).filePath(configured),
            QDir(buildDir).filePath(normalizedType + QLatin1Char('/') + configured),
            QDir(projectDir).filePath(configured),
        };
        for (const QString &candidate : explicitCandidates) {
            if (const QString found = checkCandidate(candidate); !found.isEmpty()) {
                return found;
            }
            if (!suffix.isEmpty() && !candidate.endsWith(suffix, Qt::CaseInsensitive)) {
                if (const QString foundWithSuffix = checkCandidate(candidate + suffix); !foundWithSuffix.isEmpty()) {
                    return foundWithSuffix;
                }
            }
        }
        return {};
    }

    QStringList baseNames;
    if (!project.cppTarget.empty()) {
        baseNames.append(QString::fromStdString(project.cppTarget));
    }
    const QString sanitized = sanitizeTargetName(QString::fromStdString(project.name));
    if (!sanitized.isEmpty() && !baseNames.contains(sanitized)) {
        baseNames.append(sanitized);
    }

    for (const QString &baseName : baseNames) {
        const QString fileName = (!suffix.isEmpty() && !baseName.endsWith(suffix, Qt::CaseInsensitive)) ? (baseName + suffix) : baseName;
        const QStringList candidates = {
            QDir(buildDir).filePath(fileName),
            QDir(buildDir).filePath(normalizedType + QLatin1Char('/') + fileName),
        };
        for (const QString &candidate : candidates) {
            if (const QString found = checkCandidate(candidate); !found.isEmpty()) {
                return found;
            }
        }
    }

    return {};
}

bool ProjectBuilder::needsRebuild(const QString &projectDir, const QString &buildDir, const QString &executablePath)
{
    if (executablePath.isEmpty()) {
        return true;
    }

    const QFileInfo exeInfo(executablePath);
    if (!exeInfo.exists() || !exeInfo.isFile()) {
        return true;
    }

    const QDateTime exeTime = exeInfo.lastModified();
    const QString cleanBuildDir = QDir::cleanPath(QFileInfo(buildDir).absoluteFilePath());
    const QString cleanProjectDir = QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());

    QDirIterator it(cleanProjectDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        const QString absPath = QDir::cleanPath(info.absoluteFilePath());
        if (isInsideDirectory(absPath, cleanBuildDir)) {
            continue;
        }
        if (!isCppBuildInputFile(info)) {
            continue;
        }
        if (info.lastModified() > exeTime) {
            return true;
        }
    }

    return false;
}

QString ProjectBuilder::resolveCMakeExecutable(const QString &configuredPath)
{
    const QString trimmed = configuredPath.trimmed();
    if (!trimmed.isEmpty()) {
        const QFileInfo info(trimmed);
        if (info.exists() && info.isExecutable()) {
            return info.absoluteFilePath();
        }
        return {};
    }

    return QStandardPaths::findExecutable(QStringLiteral("cmake"));
}

QString ProjectBuilder::sanitizeTargetName(const QString &projectName)
{
    QString result = projectName.trimmed().toLower();
    result.replace(QRegularExpression(QStringLiteral("[^a-z0-9_]+")), QStringLiteral("_"));
    result.replace(QRegularExpression(QStringLiteral("^_+|_+$")), QString());
    if (result.isEmpty()) {
        return QStringLiteral("kaira_game");
    }
    if (result.front().isDigit()) {
        result.prepend(QStringLiteral("game_"));
    }
    return result;
}

QString ProjectBuilder::executableSuffix()
{
#ifdef Q_OS_WIN
    return QStringLiteral(".exe");
#else
    return QString();
#endif
}

void ProjectBuilder::startConfigure()
{
    const QStringList args = configureArguments(m_projectDir, m_buildDir, m_options);
    if (m_outputLog != nullptr) {
        m_outputLog->appendMessage(i18n("Configuring project: %1 %2", m_cmakeExecutable, args.join(QLatin1Char(' '))), OutputLogWidget::LogLevel::Info);
    }

    m_process->setWorkingDirectory(m_projectDir);
    m_process->start(m_cmakeExecutable, args);
}

void ProjectBuilder::startCompile()
{
    const QStringList args = buildArguments(m_buildDir, m_options.buildType, m_options.targetName);
    if (m_outputLog != nullptr) {
        m_outputLog->appendMessage(i18n("Building project: %1 %2", m_cmakeExecutable, args.join(QLatin1Char(' '))), OutputLogWidget::LogLevel::Info);
    }

    m_process->setWorkingDirectory(m_projectDir);
    m_process->start(m_cmakeExecutable, args);
}

void ProjectBuilder::finishBuild(bool success, const QString &executablePath, const QString &summary)
{
    m_stage = Stage::Idle;
    m_cancelled = false;

    if (m_outputLog != nullptr && !summary.isEmpty()) {
        m_outputLog->appendMessage(summary, success ? OutputLogWidget::LogLevel::Info : OutputLogWidget::LogLevel::Error);
    }
    if (success) {
        notifications::notifyBuildFinished(i18n("Build Finished"), summary);
    } else {
        notifications::notifyError(i18n("Build Failed"), summary);
    }

    Q_EMIT buildFinished(success, executablePath, summary);
}

void ProjectBuilder::handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_cancelled) {
        finishBuild(false, QString(), i18n("Build cancelled."));
        return;
    }

    if (exitStatus == QProcess::CrashExit) {
        finishBuild(false, QString(), i18n("CMake terminated unexpectedly."));
        return;
    }

    if (exitCode != 0) {
        const QString stepName = (m_stage == Stage::Configuring) ? i18n("CMake configure") : i18n("Build");
        finishBuild(false, QString(), i18n("%1 failed with exit code %2.", stepName, exitCode));
        return;
    }

    if (m_stage == Stage::Configuring) {
        m_stage = Stage::Building;
        startCompile();
        return;
    }

    const QString exePath = findExecutable(m_projectDir, m_buildDir, m_project, m_options.buildType);
    if (exePath.isEmpty()) {
        finishBuild(false,
                    QString(),
                    i18n("Build completed, but could not locate the output executable in %1. Set Executable Path in Project Settings if needed.", m_buildDir));
        return;
    }

    finishBuild(true, exePath, i18n("Build succeeded: %1", exePath));
}

void ProjectBuilder::handleProcessError(QProcess::ProcessError error)
{
    if (error != QProcess::FailedToStart || m_stage == Stage::Idle) {
        return;
    }

    finishBuild(false, QString(), i18n("Failed to start CMake: %1", m_process->errorString()));
}
