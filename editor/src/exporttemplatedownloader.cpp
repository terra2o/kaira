// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "exporttemplatedownloader.h"

#include <KIO/Global>
#include <KIO/Job>
#include <KIO/StoredTransferJob>
#include <KLocalizedString>

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{

constexpr const char *kGitHubRepoSlug = "terra2o/kaira";

QString templateSubdirForTarget(exporter::ExportTarget target)
{
    switch (target) {
    case exporter::ExportTarget::Windows:
        return QStringLiteral("kaira/templates/win64");
    case exporter::ExportTarget::Linux:
        return QStringLiteral("kaira/templates/linux");
    case exporter::ExportTarget::AssetPack:
        return {};
    }
    return {};
}

} // namespace

ExportTemplateDownloader::ExportTemplateDownloader(QObject *parent)
    : QObject(parent)
{
}

ExportTemplateDownloader::~ExportTemplateDownloader()
{
    cancel();
}

QString ExportTemplateDownloader::releaseAssetNameForTarget(exporter::ExportTarget target)
{
    switch (target) {
    case exporter::ExportTarget::Windows:
        return QStringLiteral("kaira_runtime_runner-win64.exe");
    case exporter::ExportTarget::Linux:
        return QStringLiteral("kaira_runtime_runner-linux-x86_64");
    case exporter::ExportTarget::AssetPack:
        return {};
    }
    return {};
}

QString ExportTemplateDownloader::installPathForTarget(exporter::ExportTarget target)
{
    const QString subdir = templateSubdirForTarget(target);
    const QString exeName = exporter::runnerExecutableNameForTarget(target);
    if (subdir.isEmpty() || exeName.isEmpty()) {
        return {};
    }

    const QString dataRoot = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir(dataRoot).filePath(subdir + QLatin1Char('/') + exeName);
}

QUrl ExportTemplateDownloader::versionedDownloadUrl(exporter::ExportTarget target, const QString &version)
{
    const QString assetName = releaseAssetNameForTarget(target);
    if (assetName.isEmpty() || version.trimmed().isEmpty()) {
        return {};
    }
    const QString tag = version.startsWith(QLatin1Char('v')) ? version : QLatin1Char('v') + version;
    return QUrl(QStringLiteral("https://github.com/%1/releases/download/%2/%3").arg(QLatin1String(kGitHubRepoSlug), tag, assetName));
}

QUrl ExportTemplateDownloader::latestDownloadUrl(exporter::ExportTarget target)
{
    const QString assetName = releaseAssetNameForTarget(target);
    if (assetName.isEmpty()) {
        return {};
    }
    return QUrl(QStringLiteral("https://github.com/%1/releases/latest/download/%2").arg(QLatin1String(kGitHubRepoSlug), assetName));
}

QUrl ExportTemplateDownloader::releasesPageUrl()
{
    return QUrl(QStringLiteral("https://github.com/%1/releases").arg(QLatin1String(kGitHubRepoSlug)));
}

bool ExportTemplateDownloader::isDownloading() const
{
    return !m_activeJob.isNull();
}

void ExportTemplateDownloader::startDownload(exporter::ExportTarget target, const QString &version)
{
    if (isDownloading()) {
        return;
    }

    const QUrl url = versionedDownloadUrl(target, version);
    if (!url.isValid() || url.isEmpty()) {
        Q_EMIT downloadFailed(i18n("No downloadable runner template is available for this target."));
        return;
    }

    m_target = target;
    m_cancelled = false;
    beginTransfer(url, false);
}

void ExportTemplateDownloader::cancel()
{
    m_cancelled = true;
    if (!m_activeJob.isNull()) {
        KIO::Job *job = m_activeJob.data();
        m_activeJob.clear();
        job->kill(KJob::Quietly);
    }
}

void ExportTemplateDownloader::beginTransfer(const QUrl &url, bool isFallbackAttempt)
{
    KIO::StoredTransferJob *job = KIO::storedGet(url, KIO::NoReload, KIO::HideProgressInfo);
    m_activeJob = job;

    connect(job, &KJob::percentChanged, this, [this](KJob *, unsigned long percent) {
        Q_EMIT progressChanged(static_cast<int>(percent));
    });

    connect(job, &KJob::result, this, [this, job, url, isFallbackAttempt]() {
        handleJobResult(job, url, isFallbackAttempt);
    });
}

void ExportTemplateDownloader::handleJobResult(KIO::StoredTransferJob *job, const QUrl &url, bool isFallbackAttempt)
{
    m_activeJob.clear();

    if (m_cancelled) {
        return;
    }

    if (job->error() != 0) {
        // fall back to the latest release if this exact version tag has not been published yet
        if (!isFallbackAttempt) {
            const QUrl fallbackUrl = latestDownloadUrl(m_target);
            if (fallbackUrl.isValid() && fallbackUrl != url) {
                beginTransfer(fallbackUrl, true);
                return;
            }
        }
        Q_EMIT downloadFailed(
            i18n("Failed to download runner from GitHub (%1). You can download it manually from %2.", job->errorString(), releasesPageUrl().toString()));
        return;
    }

    const QByteArray payload = job->data();
    if (payload.isEmpty()) {
        Q_EMIT downloadFailed(i18n("Downloaded runner archive from %1 is empty.", url.toDisplayString()));
        return;
    }

    QString installedPath;
    QString saveError;
    if (!savePayload(payload, &installedPath, &saveError)) {
        Q_EMIT downloadFailed(saveError);
        return;
    }

    Q_EMIT progressChanged(100);
    Q_EMIT downloadFinished(installedPath);
}

bool ExportTemplateDownloader::savePayload(const QByteArray &data, QString *outInstalledPath, QString *outError) const
{
    const QString destPath = installPathForTarget(m_target);
    if (destPath.isEmpty()) {
        if (outError != nullptr) {
            *outError = i18n("Could not determine installation path for runner template.");
        }
        return false;
    }

    const QString destDir = QFileInfo(destPath).absolutePath();
    if (!QDir().mkpath(destDir)) {
        if (outError != nullptr) {
            *outError = i18n("Could not create template directory: %1", destDir);
        }
        return false;
    }

    QSaveFile file(destPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (outError != nullptr) {
            *outError = i18n("Could not write runner to %1: %2", destPath, file.errorString());
        }
        return false;
    }

    if (file.write(data) != data.size()) {
        file.cancelWriting();
        if (outError != nullptr) {
            *outError = i18n("Failed while writing runner to %1: %2", destPath, file.errorString());
        }
        return false;
    }

    if (!file.commit()) {
        if (outError != nullptr) {
            *outError = i18n("Could not finalize runner file at %1: %2", destPath, file.errorString());
        }
        return false;
    }

    if (m_target == exporter::ExportTarget::Linux) {
        const QFileDevice::Permissions perms = QFile::permissions(destPath) | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther;
        QFile::setPermissions(destPath, perms);
    }

    if (outInstalledPath != nullptr) {
        *outInstalledPath = destPath;
    }
    return true;
}
