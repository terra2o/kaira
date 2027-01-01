// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "updateversion.h"

#include <QObject>
#include <QPointer>
#include <QString>

namespace KIO
{
class Job;
class StoredTransferJob;
class FileCopyJob;
}

class QProcess;

class UpdateInstaller : public QObject
{
    Q_OBJECT

public:
    explicit UpdateInstaller(QObject *parent = nullptr);
    ~UpdateInstaller() override;

    bool isBusy() const;
    QString downloadedFilePath() const;
    void startDownload(const updater::ReleaseInfo &release, const updater::InstallInfo &installInfo);
    void applyDownloadedUpdate();
    void cancel();

Q_SIGNALS:
    void statusChanged(const QString &message);
    void progressChanged(int percent);
    void readyToApply(const QString &filePath);
    void installFinished(bool success, bool relaunchRequested, const QString &message);
    void failed(const QString &errorMessage);
    void quitRequested();

private:
    void fetchChecksums();
    void handleChecksumsResult(KIO::StoredTransferJob *job);
    void downloadPackage();
    void handleDownloadResult(KIO::FileCopyJob *job);
    bool verifyChecksum(const QString &filePath, const QString &expectedHex, QString *outError) const;
    void applyWindowsInno();
    void applyLinuxPackage();
    void cleanupDownloadedFile();

    updater::ReleaseInfo m_release;
    updater::InstallInfo m_installInfo;
    QString m_expectedSha256;
    QString m_downloadedPath;
    QPointer<KIO::Job> m_activeJob;
    QPointer<QProcess> m_installProcess;
    bool m_cancelled = false;
};
