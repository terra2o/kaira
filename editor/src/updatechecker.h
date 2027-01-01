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
}

class UpdateChecker : public QObject
{
    Q_OBJECT

public:
    explicit UpdateChecker(QObject *parent = nullptr);
    ~UpdateChecker() override;

    bool isChecking() const;
    void checkForUpdates(const QString &channel, const updater::InstallInfo &installInfo, bool manual);
    void cancel();

Q_SIGNALS:
    void updateAvailable(const updater::ReleaseInfo &release, bool manual);
    void upToDate(bool manual);
    void checkFailed(const QString &errorMessage, bool manual);

private:
    void handleResult(KIO::StoredTransferJob *job, const QString &channel, const updater::InstallInfo &installInfo, bool manual);

    QPointer<KIO::Job> m_activeJob;
    bool m_cancelled = false;
};
