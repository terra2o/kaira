// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "updateinstaller.h"

#include <KIO/FileCopyJob>
#include <KIO/Job>
#include <KIO/StoredTransferJob>
#include <KLocalizedString>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

namespace
{

QString updatesCacheDir()
{
    const QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return QDir(cacheRoot).filePath(QStringLiteral("updates"));
}

} // namespace

UpdateInstaller::UpdateInstaller(QObject *parent)
    : QObject(parent)
{
}

UpdateInstaller::~UpdateInstaller()
{
    cancel();
}

bool UpdateInstaller::isBusy() const
{
    return !m_activeJob.isNull() || !m_installProcess.isNull();
}

QString UpdateInstaller::downloadedFilePath() const
{
    return m_downloadedPath;
}

void UpdateInstaller::startDownload(const updater::ReleaseInfo &release, const updater::InstallInfo &installInfo)
{
    if (isBusy()) {
        return;
    }

    if (release.assetName.isEmpty() || !release.assetDownloadUrl.isValid() || release.assetDownloadUrl.isEmpty()) {
        Q_EMIT failed(i18n("This release does not contain a matching installer or package for your platform."));
        return;
    }

    if (!release.checksumsDownloadUrl.isValid() || release.checksumsDownloadUrl.isEmpty()) {
        Q_EMIT failed(i18n("This release is missing SHA256SUMS.txt, so the download cannot be verified."));
        return;
    }

    m_release = release;
    m_installInfo = installInfo;
    m_expectedSha256.clear();
    m_downloadedPath.clear();
    m_cancelled = false;

    fetchChecksums();
}

void UpdateInstaller::cancel()
{
    m_cancelled = true;
    if (!m_activeJob.isNull()) {
        KIO::Job *job = m_activeJob.data();
        m_activeJob.clear();
        job->kill(KJob::Quietly);
    }
    cleanupDownloadedFile();
}

void UpdateInstaller::fetchChecksums()
{
    Q_EMIT statusChanged(i18n("Fetching checksums for %1...", m_release.version.toString()));
    Q_EMIT progressChanged(0);

    KIO::StoredTransferJob *job = KIO::storedGet(m_release.checksumsDownloadUrl, KIO::NoReload, KIO::HideProgressInfo);
    m_activeJob = job;

    connect(job, &KJob::result, this, [this, job]() {
        handleChecksumsResult(job);
    });
}

void UpdateInstaller::handleChecksumsResult(KIO::StoredTransferJob *job)
{
    m_activeJob.clear();
    if (m_cancelled) {
        return;
    }

    if (job->error() != 0) {
        Q_EMIT failed(i18n("Could not download SHA256SUMS.txt: %1", job->errorString()));
        return;
    }

    m_expectedSha256 = updater::parseSha256Sums(job->data(), m_release.assetName);
    if (m_expectedSha256.isEmpty()) {
        Q_EMIT failed(i18n("SHA256SUMS.txt does not contain an entry for %1.", m_release.assetName));
        return;
    }

    downloadPackage();
}

void UpdateInstaller::downloadPackage()
{
    const QString cacheDir = updatesCacheDir();
    if (!QDir().mkpath(cacheDir)) {
        Q_EMIT failed(i18n("Could not create update cache directory: %1", cacheDir));
        return;
    }

    m_downloadedPath = QDir(cacheDir).filePath(m_release.assetName);
    QFile::remove(m_downloadedPath);

    Q_EMIT statusChanged(i18n("Downloading %1...", m_release.assetName));

    const QUrl destUrl = QUrl::fromLocalFile(m_downloadedPath);
    KIO::FileCopyJob *job = KIO::file_copy(m_release.assetDownloadUrl, destUrl, -1, KIO::Overwrite | KIO::HideProgressInfo);
    m_activeJob = job;

    connect(job, &KJob::percentChanged, this, [this](KJob *, unsigned long percent) {
        Q_EMIT progressChanged(static_cast<int>(percent));
    });

    connect(job, &KJob::result, this, [this, job]() {
        handleDownloadResult(job);
    });
}

void UpdateInstaller::handleDownloadResult(KIO::FileCopyJob *job)
{
    m_activeJob.clear();
    if (m_cancelled) {
        cleanupDownloadedFile();
        return;
    }

    if (job->error() != 0) {
        cleanupDownloadedFile();
        Q_EMIT failed(i18n("Could not download %1: %2", m_release.assetName, job->errorString()));
        return;
    }

    Q_EMIT statusChanged(i18n("Verifying SHA-256 checksum..."));
    QString verifyError;
    if (!verifyChecksum(m_downloadedPath, m_expectedSha256, &verifyError)) {
        cleanupDownloadedFile();
        Q_EMIT failed(verifyError);
        return;
    }

    Q_EMIT progressChanged(100);
    Q_EMIT readyToApply(m_downloadedPath);
}

bool UpdateInstaller::verifyChecksum(const QString &filePath, const QString &expectedHex, QString *outError) const
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (outError != nullptr) {
            *outError = i18n("Could not open downloaded update for verification: %1", file.errorString());
        }
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        if (outError != nullptr) {
            *outError = i18n("Failed while hashing downloaded update file.");
        }
        return false;
    }

    const QString actualHex = QString::fromLatin1(hash.result().toHex()).toLower();
    if (actualHex != expectedHex.toLower()) {
        if (outError != nullptr) {
            *outError = i18n("Checksum mismatch for %1. The downloaded file was deleted.", QFileInfo(filePath).fileName());
        }
        return false;
    }
    return true;
}

void UpdateInstaller::applyDownloadedUpdate()
{
    if (m_downloadedPath.isEmpty() || !QFileInfo::exists(m_downloadedPath)) {
        Q_EMIT failed(i18n("Downloaded update file is missing."));
        return;
    }

    switch (m_installInfo.kind) {
    case updater::InstallKind::WindowsInno:
        applyWindowsInno();
        break;
    case updater::InstallKind::LinuxRpm:
    case updater::InstallKind::LinuxDeb:
        applyLinuxPackage();
        break;
    case updater::InstallKind::WindowsPortable:
    case updater::InstallKind::Flatpak:
    case updater::InstallKind::SourceBuild:
    case updater::InstallKind::Unknown:
        Q_EMIT failed(i18n("In-app installation is not supported for this install type."));
        break;
    }
}

void UpdateInstaller::applyWindowsInno()
{
    QStringList args = {
        QStringLiteral("/SILENT"),
        QStringLiteral("/SP-"),
        QStringLiteral("/CLOSEAPPLICATIONS"),
        QStringLiteral("/CURRENTUSER"),
        QStringLiteral("/relaunch=1"),
    };
    if (!m_installInfo.installRoot.isEmpty()) {
        args.append(QStringLiteral("/DIR=%1").arg(QDir::toNativeSeparators(m_installInfo.installRoot)));
    }

    const bool started = QProcess::startDetached(m_downloadedPath, args);
    if (!started) {
        Q_EMIT failed(i18n("Could not launch installer %1.", m_downloadedPath));
        return;
    }

    Q_EMIT quitRequested();
}

void UpdateInstaller::applyLinuxPackage()
{
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    const QString pkgManagerName = (m_installInfo.kind == updater::InstallKind::LinuxRpm) ? QStringLiteral("dnf") : QStringLiteral("apt-get");
    const QString pkgManager = QStandardPaths::findExecutable(pkgManagerName);

    if (pkexec.isEmpty() || pkgManager.isEmpty()) {
        // fall back to system package GUI (Discover / GNOME Software) when pkexec or CLI tool is absent
        const bool opened = QDesktopServices::openUrl(QUrl::fromLocalFile(m_downloadedPath));
        if (opened) {
            Q_EMIT installFinished(true, false, i18n("Opened %1 in your software installer.", QFileInfo(m_downloadedPath).fileName()));
        } else {
            Q_EMIT failed(i18n("Could not run %1 or open %2. Install it manually with your package manager.", pkgManagerName, m_downloadedPath));
        }
        return;
    }

    Q_EMIT statusChanged(i18n("Installing %1 via %2...", m_release.assetName, pkgManagerName));

    auto *process = new QProcess(this);
    m_installProcess = process;
    const QStringList args = {pkgManager, QStringLiteral("install"), QStringLiteral("-y"), m_downloadedPath};

    connect(process,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this,
            [this, process, pkgManagerName](int exitCode, QProcess::ExitStatus exitStatus) {
                const QString stderrText = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
                process->deleteLater();
                m_installProcess.clear();

                if (exitStatus == QProcess::NormalExit && exitCode == 0) {
                    cleanupDownloadedFile();
                    Q_EMIT installFinished(true, true, i18n("Kaira %1 installed successfully.", m_release.version.toString()));
                    return;
                }

                // polkit exits 126 when the user cancels authorization
                if (exitCode == 126) {
                    Q_EMIT installFinished(false, false, i18n("Update installation was cancelled."));
                    return;
                }

                const QString detail = stderrText.isEmpty() ? i18n("%1 exited with code %2.", pkgManagerName, exitCode) : stderrText;
                Q_EMIT failed(i18n("Package installation failed: %1", detail));
            });

    process->start(pkexec, args);
    if (!process->waitForStarted(3000)) {
        const QString err = process->errorString();
        process->deleteLater();
        m_installProcess.clear();
        Q_EMIT failed(i18n("Could not start pkexec: %1", err));
    }
}

void UpdateInstaller::cleanupDownloadedFile()
{
    if (!m_downloadedPath.isEmpty()) {
        QFile::remove(m_downloadedPath);
        m_downloadedPath.clear();
    }
}
