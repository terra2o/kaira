// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "jobmanager.h"

#include <QMetaObject>

#include <ThreadWeaver/Job>
#include <ThreadWeaver/Queue>

namespace
{
JobManager *s_instance = nullptr;

class FunctionJob : public ThreadWeaver::Job
{
public:
    FunctionJob(QString label, JobManager::TaskFn task, JobManager *manager)
        : m_label(std::move(label))
        , m_task(std::move(task))
        , m_manager(manager)
    {
    }

    void run(ThreadWeaver::JobPointer, ThreadWeaver::Thread *) override
    {
        QString error;
        if (m_task) {
            error = m_task();
        }

        if (m_manager == nullptr) {
            return;
        }

        if (error.isEmpty()) {
            QMetaObject::invokeMethod(
                m_manager,
                [manager = m_manager, label = m_label]() {
                    Q_EMIT manager->jobFinished(label);
                },
                Qt::QueuedConnection);
        } else {
            QMetaObject::invokeMethod(
                m_manager,
                [manager = m_manager, label = m_label, error]() {
                    Q_EMIT manager->jobFailed(label, error);
                },
                Qt::QueuedConnection);
        }
    }

private:
    QString m_label;
    JobManager::TaskFn m_task;
    JobManager *m_manager = nullptr;
};
} // namespace

JobManager::JobManager(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
}

JobManager::~JobManager()
{
    shutdown();
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

JobManager *JobManager::instance()
{
    return s_instance;
}

void JobManager::enqueueTask(const QString &label, TaskFn task)
{
    if (m_shuttingDown || !task) {
        return;
    }

    const int count = ++m_activeCount;
    Q_EMIT activeCountChanged(count);
    Q_EMIT jobStarted(label);

    auto wrappedTask = [this, task = std::move(task)]() -> QString {
        const QString error = task();
        decrementActive();
        return error;
    };

    ThreadWeaver::JobPointer job(new FunctionJob(label, std::move(wrappedTask), this));
    ThreadWeaver::Queue::instance()->enqueue(job);
}

void JobManager::enqueueJob(ThreadWeaver::JobPointer job)
{
    if (m_shuttingDown || !job) {
        return;
    }
    ThreadWeaver::Queue::instance()->enqueue(job);
}

int JobManager::activeCount() const
{
    return m_activeCount.load();
}

void JobManager::shutdown()
{
    if (m_shuttingDown) {
        return;
    }
    m_shuttingDown = true;

    auto *queue = ThreadWeaver::Queue::instance();
    if (queue != nullptr) {
        queue->requestAbort();
        queue->finish();
    }
}

void JobManager::decrementActive()
{
    const int count = --m_activeCount;
    QMetaObject::invokeMethod(
        this,
        [this, count]() {
            Q_EMIT activeCountChanged(count);
        },
        Qt::QueuedConnection);
}
