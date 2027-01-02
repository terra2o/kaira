// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "projectexporter.h"
#include "winpeicon.h"

#include <kaira/shared/project_binary_serializer.hpp>
#include <kaira/shared/project_serializer.hpp>
#include <kaira/shared/scene_binary_serializer.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KArchive>
#include <KLocalizedString>
#include <KTar>
#include <KZip>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>

#include <cstdint>
#include <memory>
#include <vector>

namespace
{

bool shouldExcludePath(const QString &relativePath,
                       const QString &absolutePath,
                       const QString &outputAbsolutePath,
                       const QString &outputDirAbsolutePath,
                       const QStringList &extraExcludes)
{
    if (absolutePath == outputAbsolutePath) {
        return true;
    }

    if (!outputDirAbsolutePath.isEmpty()) {
        const QString normalizedDir = outputDirAbsolutePath.endsWith(QLatin1Char('/')) ? outputDirAbsolutePath : outputDirAbsolutePath + QLatin1Char('/');
        if (absolutePath == outputDirAbsolutePath || absolutePath.startsWith(normalizedDir)) {
            return true;
        }
    }

    static const QSet<QString> excludedNames = {
        QStringLiteral(".git"),
        QStringLiteral("build"),
        QStringLiteral(".cache"),
        QStringLiteral("export"),
    };

    const QStringList parts = relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (excludedNames.contains(part)) {
            return true;
        }
    }

    for (const QString &pattern : extraExcludes) {
        if (!pattern.isEmpty() && relativePath.contains(pattern)) {
            return true;
        }
    }

    return false;
}

std::unique_ptr<KArchive> createArchive(const QString &outputPath, QString *errorOut)
{
    const QString lower = outputPath.toLower();
    if (lower.endsWith(QStringLiteral(".zip"))) {
        return std::make_unique<KZip>(outputPath);
    }

    if (lower.endsWith(QStringLiteral(".tar.gz")) || lower.endsWith(QStringLiteral(".tgz"))) {
        return std::make_unique<KTar>(outputPath, QStringLiteral("application/x-gzip"));
    }

    if (errorOut != nullptr) {
        *errorOut = i18n("Unsupported archive format: %1. Use .zip or .tar.gz.", outputPath);
    }
    return nullptr;
}

struct FileEntry {
    QString absolutePath;
    QString relativePath;
};

QList<FileEntry>
collectProjectFiles(const QString &projectDir, const QString &outputAbsolutePath, const QString &outputDirAbsolutePath, const QStringList &extraExcludes)
{
    QList<FileEntry> files;
    const QDir root(projectDir);
    QDirIterator it(projectDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);

    while (it.hasNext()) {
        const QString absolutePath = it.next();
        const QFileInfo info(absolutePath);
        const QString relativePath = QDir::cleanPath(root.relativeFilePath(absolutePath));

        if (shouldExcludePath(relativePath, info.absoluteFilePath(), outputAbsolutePath, outputDirAbsolutePath, extraExcludes)) {
            continue;
        }

        files.append({info.absoluteFilePath(), relativePath});
    }

    return files;
}

QString writeCookedProject(KArchive &archive, const FileEntry &entry)
{
    kaira::shared::Project project;
    const auto loadResult = kaira::shared::loadProject(entry.absolutePath.toStdString(), project);
    if (!loadResult.ok) {
        return i18n("Failed to parse %1 while cooking: %2", entry.relativePath, QString::fromStdString(loadResult.error));
    }

    std::vector<std::uint8_t> cookedBytes;
    const auto saveResult = kaira::shared::saveProjectBinaryToBytes(project, cookedBytes);
    if (!saveResult.ok) {
        return i18n("Failed to cook %1: %2", entry.relativePath, QString::fromStdString(saveResult.error));
    }

    const QString targetPath = QString::fromUtf8(kaira::shared::kBinaryProjectManifestFilename);
    const QByteArray payload(reinterpret_cast<const char *>(cookedBytes.data()), static_cast<qsizetype>(cookedBytes.size()));
    if (!archive.writeFile(targetPath, payload)) {
        return i18n("Failed to write cooked file to archive: %1", targetPath);
    }
    return {};
}

QString writeCookedScene(KArchive &archive, const FileEntry &entry)
{
    kaira::shared::Scene scene;
    const auto loadResult = kaira::shared::loadScene(entry.absolutePath.toStdString(), scene);
    if (!loadResult.ok) {
        return i18n("Failed to parse %1 while cooking: %2", entry.relativePath, QString::fromStdString(loadResult.error));
    }

    std::vector<std::uint8_t> cookedBytes;
    const auto saveResult = kaira::shared::saveSceneBinaryToBytes(scene, cookedBytes);
    if (!saveResult.ok) {
        return i18n("Failed to cook %1: %2", entry.relativePath, QString::fromStdString(saveResult.error));
    }

    const std::string targetUtf8 = kaira::shared::binaryScenePathFor(entry.relativePath.toStdString());
    const QString targetPath = QString::fromStdString(targetUtf8);
    const QByteArray payload(reinterpret_cast<const char *>(cookedBytes.data()), static_cast<qsizetype>(cookedBytes.size()));
    if (!archive.writeFile(targetPath, payload)) {
        return i18n("Failed to write cooked file to archive: %1", targetPath);
    }
    return {};
}

QString addFilesToArchive(KArchive &archive, const QList<FileEntry> &files, const exporter::ExportOptions &options)
{
    const int total = static_cast<int>(files.size());
    for (int i = 0; i < total; ++i) {
        const FileEntry &entry = files.at(i);
        if (options.onProgress) {
            options.onProgress(i + 1, total, entry.relativePath);
        }

        if (options.cookAssets) {
            if (entry.relativePath == QLatin1String("project.kaira")) {
                const QString cookError = writeCookedProject(archive, entry);
                if (!cookError.isEmpty()) {
                    return cookError;
                }
                continue;
            }
            if (entry.relativePath.endsWith(QLatin1String(".kscene"), Qt::CaseInsensitive)) {
                const QString cookError = writeCookedScene(archive, entry);
                if (!cookError.isEmpty()) {
                    return cookError;
                }
                continue;
            }
        }

        if (!archive.addLocalFile(entry.absolutePath, entry.relativePath)) {
            return i18n("Failed to add file to archive: %1", entry.relativePath);
        }
    }

    return {};
}

QString resolveStandaloneExecutableName(const exporter::StandaloneExportOptions &options)
{
    if (!options.executableName.trimmed().isEmpty()) {
        return options.executableName.trimmed();
    }

    QString projectName;
    const QString manifestPath = QDir(options.projectDir).filePath(QStringLiteral("project.kaira"));
    kaira::shared::Project project;
    if (kaira::shared::loadProject(manifestPath.toStdString(), project).ok && !project.name.empty()) {
        projectName = QString::fromStdString(project.name);
    } else {
        projectName = QFileInfo(options.runnerPath).completeBaseName();
    }

    return exporter::sanitizeExecutableName(projectName, options.runnerPath);
}

QString resolveWindowsExportIconPath(const exporter::StandaloneExportOptions &options)
{
    const QString overridePath = options.iconPath.trimmed();
    if (!overridePath.isEmpty()) {
        return QFileInfo(overridePath).absoluteFilePath();
    }

    const QString manifestPath = QDir(options.projectDir).filePath(QStringLiteral("project.kaira"));
    kaira::shared::Project project;
    if (kaira::shared::loadProject(manifestPath.toStdString(), project).ok && !project.icon.empty()) {
        const QString projectIcon = QString::fromStdString(project.icon);
        const QFileInfo iconInfo(projectIcon);
        return iconInfo.isRelative() ? QDir(options.projectDir).filePath(projectIcon) : projectIcon;
    }
    return {};
}

} // namespace

namespace exporter
{

ExportTarget nativeExportTarget()
{
#ifdef Q_OS_WIN
    return ExportTarget::Windows;
#else
    return ExportTarget::Linux;
#endif
}

QString runnerExecutableNameForTarget(ExportTarget target)
{
    switch (target) {
    case ExportTarget::Linux:
        return QStringLiteral("kaira_runtime_runner");
    case ExportTarget::Windows:
        return QStringLiteral("kaira_runtime_runner.exe");
    case ExportTarget::AssetPack:
        return {};
    }
    return {};
}

QString findExportRunner(ExportTarget target)
{
    const QString exeName = runnerExecutableNameForTarget(target);
    if (exeName.isEmpty()) {
        return {};
    }

    const QString templateSubdir = (target == ExportTarget::Windows) ? QStringLiteral("templates/win64/") : QStringLiteral("templates/linux/");
    const QDir appDir(QCoreApplication::applicationDirPath());

    QStringList candidates = {
        appDir.filePath(exeName),
        appDir.filePath(QStringLiteral("../runtime/") + exeName),
    };
    if (target == ExportTarget::Windows) {
        candidates.append(appDir.filePath(QStringLiteral("../../build-win64/runtime/") + exeName));
    }

    const QStringList appDataMatches = QStandardPaths::locateAll(QStandardPaths::AppDataLocation, templateSubdir + exeName);
    candidates.append(appDataMatches);

    const QStringList genericDataMatches = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("kaira/") + templateSubdir + exeName);
    candidates.append(genericDataMatches);

    const bool requireHostExecutable = (target == nativeExportTarget());
    for (const QString &candidate : candidates) {
        const QFileInfo info(candidate);
        if (!info.exists() || !info.isFile()) {
            continue;
        }
        if (requireHostExecutable && !info.isExecutable()) {
            continue;
        }
        return info.absoluteFilePath();
    }

    if (requireHostExecutable) {
        return QStandardPaths::findExecutable(exeName);
    }
    return {};
}

QString sanitizeExecutableName(const QString &projectName, const QString &sourceRunnerPath)
{
    QString result;
    result.reserve(projectName.size());
    bool lastWasSep = false;
    for (const QChar ch : projectName.trimmed()) {
        if (ch.isLetterOrNumber()) {
            result.append(ch.toLower());
            lastWasSep = false;
        } else if (ch == QLatin1Char('_') || ch == QLatin1Char('-') || ch.isSpace()) {
            if (!lastWasSep && !result.isEmpty()) {
                result.append(QLatin1Char('_'));
                lastWasSep = true;
            }
        }
    }
    while (result.endsWith(QLatin1Char('_'))) {
        result.chop(1);
    }
    if (result.isEmpty()) {
        result = QStringLiteral("game");
    }

    const bool runnerIsWindows = sourceRunnerPath.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive);
#ifdef Q_OS_WIN
    const bool needsExe = true;
#else
    const bool needsExe = runnerIsWindows;
#endif
    if (needsExe && !result.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) {
        result += QStringLiteral(".exe");
    }

    return result;
}

QString exportProjectBundleInternal(const exporter::ExportOptions &options, const QString &excludedOutputDir)
{
    if (options.projectDir.isEmpty()) {
        return i18n("Project directory is empty.");
    }
    if (options.outputPath.isEmpty()) {
        return i18n("Output archive path is empty.");
    }

    const QFileInfo dirInfo(options.projectDir);
    if (!dirInfo.exists() || !dirInfo.isDir()) {
        return i18n("Project directory does not exist: %1", options.projectDir);
    }

    const QString outputAbsolutePath = QFileInfo(options.outputPath).absoluteFilePath();

    QString error;
    std::unique_ptr<KArchive> archive = createArchive(outputAbsolutePath, &error);
    if (!archive) {
        return error;
    }

    if (!archive->open(QIODevice::WriteOnly)) {
        return i18n("Could not open archive for writing: %1", outputAbsolutePath);
    }

    const QList<FileEntry> files = collectProjectFiles(dirInfo.absoluteFilePath(), outputAbsolutePath, excludedOutputDir, options.extraExcludes);
    const QString addError = addFilesToArchive(*archive, files, options);
    if (!addError.isEmpty()) {
        archive->close();
        return addError;
    }

    if (!archive->close()) {
        return i18n("Failed to finalize archive: %1", outputAbsolutePath);
    }

    return {};
}

QString exportProjectBundle(const ExportOptions &options)
{
    return exportProjectBundleInternal(options, {});
}

QString exportStandaloneBundle(const StandaloneExportOptions &options, QString *outExecutablePath)
{
    if (options.projectDir.isEmpty()) {
        return i18n("Project directory is empty.");
    }
    if (options.outputDir.isEmpty()) {
        return i18n("Output directory is empty.");
    }
    if (options.runnerPath.isEmpty()) {
        return i18n("Runtime executable path is empty.");
    }

    const QFileInfo dirInfo(options.projectDir);
    if (!dirInfo.exists() || !dirInfo.isDir()) {
        return i18n("Project directory does not exist: %1", options.projectDir);
    }

    const QFileInfo runnerInfo(options.runnerPath);
    if (!runnerInfo.exists() || !runnerInfo.isFile()) {
        return i18n("Runtime executable does not exist: %1", options.runnerPath);
    }

    const QString outputAbsDir = QFileInfo(options.outputDir).absoluteFilePath();
    if (!QDir().mkpath(outputAbsDir)) {
        return i18n("Could not create output directory: %1", outputAbsDir);
    }

    const QString packPath = QDir(outputAbsDir).filePath(QStringLiteral("game.zip"));
    ExportOptions archiveOptions;
    archiveOptions.projectDir = options.projectDir;
    archiveOptions.outputPath = packPath;
    archiveOptions.extraExcludes = options.extraExcludes;
    archiveOptions.cookAssets = options.cookAssets;
    archiveOptions.onProgress = options.onProgress;

    // exclude the standalone output directory so repeated exports inside the project never pack themselves
    const QString archiveError = exportProjectBundleInternal(archiveOptions, outputAbsDir);
    if (!archiveError.isEmpty()) {
        return archiveError;
    }

    const QString exeName = resolveStandaloneExecutableName(options);
    const QString destExePath = QDir(outputAbsDir).filePath(exeName);
    const QString srcExePath = runnerInfo.absoluteFilePath();

    // avoid deleting the source binary if the user exports onto the same directory
    if (QFileInfo(destExePath).absoluteFilePath() != srcExePath) {
        if (QFileInfo::exists(destExePath) && !QFile::remove(destExePath)) {
            return i18n("Could not replace existing executable: %1", destExePath);
        }
        if (!QFile::copy(srcExePath, destExePath)) {
            return i18n("Could not copy runtime executable from %1 to %2", srcExePath, destExePath);
        }
    }

#ifndef Q_OS_WIN
    const QFileDevice::Permissions sourcePerms = runnerInfo.permissions();
    const QFileDevice::Permissions execPerms = sourcePerms | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther;
    QFile::setPermissions(destExePath, execPerms);
#endif

    const bool isWindowsExe = exeName.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive) || srcExePath.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive);
    if (isWindowsExe && options.embedIcon) {
        const QString iconPath = resolveWindowsExportIconPath(options);
        if (!iconPath.isEmpty()) {
            const QString iconError = winpeicon::embedIconInWindowsExecutable(destExePath, iconPath);
            if (!iconError.isEmpty()) {
                return iconError;
            }
        }
    }

    if (outExecutablePath != nullptr) {
        *outExecutablePath = destExePath;
    }

    return {};
}

} // namespace exporter
