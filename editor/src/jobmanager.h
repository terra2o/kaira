// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>

#include <ThreadWeaver/JobPointer>

#include <atomic>
#include <functional>

class JobManager : public QObject
{
    Q_OBJECT

public:
    using TaskFn = std::function<QString()>;

    explicit JobManager(QObject *parent = nullptr);
    ~JobManager() override;

    static JobManager *instance();

    /// enqueues a background task; return an empty string on success or an error message on failure.
    void enqueueTask(const QString &label, TaskFn task);

    /// enqueues a raw ThreadWeaver job managed by the shared queue.
    void enqueueJob(ThreadWeaver::JobPointer job);

    int activeCount() const;
    void shutdown();

Q_SIGNALS:
    void jobStarted(const QString &label);
    void jobFinished(const QString &label);
    void jobFailed(const QString &label, const QString &error);
    void activeCountChanged(int count);

private:
    void decrementActive();

    std::atomic<int> m_activeCount{0};
    bool m_shuttingDown = false;
};
