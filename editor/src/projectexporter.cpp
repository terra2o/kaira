// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "projectexporter.h"

#include <kaira/shared/project_binary_serializer.hpp>
#include <kaira/shared/project_serializer.hpp>
#include <kaira/shared/scene_binary_serializer.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KArchive>
#include <KLocalizedString>
#include <KTar>
#include <KZip>

#include <QByteArray>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSet>
#include <QStringList>

#include <cstdint>
#include <memory>
#include <vector>

namespace
{

bool shouldExcludePath(const QString &relativePath, const QString &absolutePath, const QString &outputAbsolutePath, const QStringList &extraExcludes)
{
    if (absolutePath == outputAbsolutePath) {
        return true;
    }

    static const QSet<QString> excludedNames = {
        QStringLiteral(".git"),
        QStringLiteral("build"),
        QStringLiteral(".cache"),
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

QList<FileEntry> collectProjectFiles(const QString &projectDir, const QString &outputAbsolutePath, const QStringList &extraExcludes)
{
    QList<FileEntry> files;
    const QDir root(projectDir);
    QDirIterator it(projectDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);

    while (it.hasNext()) {
        const QString absolutePath = it.next();
        const QFileInfo info(absolutePath);
        const QString relativePath = QDir::cleanPath(root.relativeFilePath(absolutePath));

        if (shouldExcludePath(relativePath, info.absoluteFilePath(), outputAbsolutePath, extraExcludes)) {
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

} // namespace

namespace exporter
{

QString exportProjectBundle(const ExportOptions &options)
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

    const QList<FileEntry> files = collectProjectFiles(dirInfo.absoluteFilePath(), outputAbsolutePath, options.extraExcludes);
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

} // namespace exporter
