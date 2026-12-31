// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>

#include <functional>

namespace exporter
{

struct ExportOptions {
    QString projectDir;
    QString outputPath;
    QStringList extraExcludes;
    bool cookAssets = false;
    std::function<void(int current, int total, const QString &relativePath)> onProgress;
};

/// packages the project directory into a .zip or .tar.gz archive using KArchive.
/// returns an empty string on success or an error message on failure.
QString exportProjectBundle(const ExportOptions &options);

} // namespace exporter
