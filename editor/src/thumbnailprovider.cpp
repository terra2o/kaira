// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "thumbnailprovider.h"
#include "jobmanager.h"

#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QPixmap>
#include <QSize>

#include <ThreadWeaver/Job>

namespace
{
class ThumbnailJob : public ThreadWeaver::Job
{
public:
    ThumbnailJob(QString filePath,
                 QDateTime lastModified,
                 int iconSize,
                 ThumbnailProvider *provider,
                 std::function<void(const QString &, const QDateTime &, const QImage &)> callback)
        : m_filePath(std::move(filePath))
        , m_lastModified(std::move(lastModified))
        , m_iconSize(iconSize)
        , m_provider(provider)
        , m_callback(std::move(callback))
    {
    }

    void run(ThreadWeaver::JobPointer, ThreadWeaver::Thread *) override
    {
        QImageReader reader(m_filePath);
        reader.setAutoTransform(true);

        const QSize originalSize = reader.size();
        if (originalSize.isValid()) {
            const QSize targetSize = originalSize.scaled(m_iconSize, m_iconSize, Qt::KeepAspectRatio);
            reader.setScaledSize(targetSize);
        }

        const QImage image = reader.read();
        if (m_provider == nullptr) {
            return;
        }

        QMetaObject::invokeMethod(
            m_provider,
            [callback = m_callback, path = m_filePath, modified = m_lastModified, image]() {
                callback(path, modified, image);
            },
            Qt::QueuedConnection);
    }

private:
    QString m_filePath;
    QDateTime m_lastModified;
    int m_iconSize = 24;
    ThumbnailProvider *m_provider = nullptr;
    std::function<void(const QString &, const QDateTime &, const QImage &)> m_callback;
};
} // namespace

ThumbnailProvider::ThumbnailProvider(int iconSize, QObject *parent)
    : QObject(parent)
    , m_iconSize(iconSize)
{
}

bool ThumbnailProvider::isImageFile(const QString &filePath)
{
    static const QStringList kImageExtensions = {
        QStringLiteral("png"),
        QStringLiteral("jpg"),
        QStringLiteral("jpeg"),
        QStringLiteral("webp"),
        QStringLiteral("bmp"),
    };
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    return kImageExtensions.contains(suffix);
}

QIcon ThumbnailProvider::thumbnailForFile(const QString &filePath)
{
    if (!isImageFile(filePath)) {
        return {};
    }

    const QFileInfo info(filePath);
    const QDateTime modified = info.lastModified();

    const auto it = m_cache.constFind(filePath);
    if (it != m_cache.cend() && it->lastModified == modified) {
        return it->icon;
    }

    if (m_pending.contains(filePath)) {
        return {};
    }

    auto *jobManager = JobManager::instance();
    if (jobManager == nullptr) {
        return {};
    }

    m_pending.insert(filePath);
    auto callback = [this](const QString &path, const QDateTime &lastModified, const QImage &image) {
        m_pending.remove(path);
        if (image.isNull()) {
            return;
        }
        m_cache.insert(path, CacheEntry{lastModified, QIcon(QPixmap::fromImage(image))});
        Q_EMIT thumbnailReady(path);
    };

    ThreadWeaver::JobPointer job(new ThumbnailJob(filePath, modified, m_iconSize, this, std::move(callback)));
    jobManager->enqueueJob(job);
    return {};
}
