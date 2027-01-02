// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>

#include <functional>

namespace exporter
{

enum class ExportMode {
    AssetPack,
    Standalone,
};

enum class ExportTarget {
    Linux,
    Windows,
    AssetPack,
};

struct ExportOptions {
    QString projectDir;
    QString outputPath;
    QStringList extraExcludes;
    bool cookAssets = false;
    std::function<void(int current, int total, const QString &relativePath)> onProgress;
};

struct StandaloneExportOptions {
    QString projectDir;
    QString outputDir;
    QString runnerPath;
    QString executableName;
    QString iconPath; ///< optional override image (.ico/.png/.bmp/.jpg) to embed into Windows executables
    QStringList extraExcludes;
    bool cookAssets = true;
    bool embedIcon = true; ///< when true, embed iconPath or project.icon into Windows executables
    std::function<void(int current, int total, const QString &relativePath)> onProgress;
};

/// returns the host platform export target.
ExportTarget nativeExportTarget();

/// returns the default runtime runner filename for target (empty for AssetPack).
QString runnerExecutableNameForTarget(ExportTarget target);

/// searches beside the running binary, build output dirs, XDG data template dirs, and PATH
/// for the runtime runner matching target.
QString findExportRunner(ExportTarget target);

/// returns a filesystem-safe executable name derived from projectName.
/// preserves a .exe suffix when sourceRunnerPath targets Windows or when built on Windows.
QString sanitizeExecutableName(const QString &projectName, const QString &sourceRunnerPath = {});

/// packages the project directory into a .zip or .tar.gz archive using KArchive.
/// returns an empty string on success or an error message on failure.
QString exportProjectBundle(const ExportOptions &options);

/// packages the project into <outputDir>/game.zip and copies runnerPath next to it
/// with executable permissions preserved on Unix.
/// returns an empty string on success or an error message on failure.
QString exportStandaloneBundle(const StandaloneExportOptions &options, QString *outExecutablePath = nullptr);

} // namespace exporter
