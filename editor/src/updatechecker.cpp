// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "updatechecker.h"

#include <KIO/Job>
#include <KIO/StoredTransferJob>
#include <KLocalizedString>

#include <QUrl>

namespace
{
constexpr const char *kGitHubReleasesApiUrl = "https://api.github.com/repos/terra2o/kaira/releases?per_page=20";
} // namespace

UpdateChecker::UpdateChecker(QObject *parent)
    : QObject(parent)
{
}

UpdateChecker::~UpdateChecker()
{
    cancel();
}

bool UpdateChecker::isChecking() const
{
    return !m_activeJob.isNull();
}

void UpdateChecker::checkForUpdates(const QString &channel, const updater::InstallInfo &installInfo, bool manual)
{
    if (isChecking()) {
        return;
    }

    m_cancelled = false;
    const QUrl url(QString::fromLatin1(kGitHubReleasesApiUrl));
    KIO::StoredTransferJob *job = KIO::storedGet(url, KIO::NoReload, KIO::HideProgressInfo);
    job->addMetaData(QStringLiteral("customHTTPHeader"), QStringLiteral("Accept: application/vnd.github+json"));
    job->addMetaData(QStringLiteral("UserAgent"), QStringLiteral("kaira-editor/%1").arg(QStringLiteral(KAIRA_VERSION)));
    m_activeJob = job;

    connect(job, &KJob::result, this, [this, job, channel, installInfo, manual]() {
        handleResult(job, channel, installInfo, manual);
    });
}

void UpdateChecker::cancel()
{
    m_cancelled = true;
    if (!m_activeJob.isNull()) {
        KIO::Job *job = m_activeJob.data();
        m_activeJob.clear();
        job->kill(KJob::Quietly);
    }
}

void UpdateChecker::handleResult(KIO::StoredTransferJob *job, const QString &channel, const updater::InstallInfo &installInfo, bool manual)
{
    m_activeJob.clear();
    if (m_cancelled) {
        return;
    }

    if (job->error() != 0) {
        Q_EMIT checkFailed(i18n("Could not check for updates: %1", job->errorString()), manual);
        return;
    }

    const auto currentVersion = updater::parseVersion(QStringLiteral(KAIRA_VERSION));
    if (!currentVersion.has_value()) {
        Q_EMIT checkFailed(i18n("Could not parse current Kaira version (%1).", QStringLiteral(KAIRA_VERSION)), manual);
        return;
    }

    const auto latestRelease = updater::selectBestReleaseFromJson(job->data(), channel, installInfo);
    if (!latestRelease.has_value() || !updater::isNewerVersion(latestRelease->version, *currentVersion)) {
        Q_EMIT upToDate(manual);
        return;
    }

    Q_EMIT updateAvailable(*latestRelease, manual);
}
