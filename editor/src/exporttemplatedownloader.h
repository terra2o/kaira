// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "projectexporter.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

namespace KIO
{
class Job;
class StoredTransferJob;
}

class ExportTemplateDownloader : public QObject
{
    Q_OBJECT

public:
    explicit ExportTemplateDownloader(QObject *parent = nullptr);
    ~ExportTemplateDownloader() override;

    static QString releaseAssetNameForTarget(exporter::ExportTarget target);
    static QString installPathForTarget(exporter::ExportTarget target);
    static QUrl versionedDownloadUrl(exporter::ExportTarget target, const QString &version = QStringLiteral(KAIRA_VERSION));
    static QUrl latestDownloadUrl(exporter::ExportTarget target);
    static QUrl releasesPageUrl();

    bool isDownloading() const;
    void startDownload(exporter::ExportTarget target, const QString &version = QStringLiteral(KAIRA_VERSION));
    void cancel();

Q_SIGNALS:
    void progressChanged(int percent);
    void downloadFinished(const QString &installedPath);
    void downloadFailed(const QString &errorMessage);

private:
    void beginTransfer(const QUrl &url, bool isFallbackAttempt);
    void handleJobResult(KIO::StoredTransferJob *job, const QUrl &url, bool isFallbackAttempt);
    bool savePayload(const QByteArray &data, QString *outInstalledPath, QString *outError) const;

    exporter::ExportTarget m_target = exporter::ExportTarget::Windows;
    QPointer<KIO::Job> m_activeJob;
    bool m_cancelled = false;
};
