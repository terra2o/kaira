// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "assetmetadataprovider.h"
#include "jobmanager.h"

#include <KFileMetaData/Extractor>
#include <KFileMetaData/ExtractorCollection>
#include <KFileMetaData/PropertyInfo>
#include <KFileMetaData/SimpleExtractionResult>

#include <QFileInfo>
#include <QMetaObject>
#include <QMimeDatabase>
#include <QMimeType>

#include <ThreadWeaver/Job>

namespace
{
AssetMetadata extractMetadata(const QString &filePath)
{
    AssetMetadata meta;
    const QFileInfo info(filePath);
    if (!info.isFile()) {
        return meta;
    }

    meta.fileSizeBytes = info.size();

    QMimeDatabase mimeDb;
    const QMimeType mime = mimeDb.mimeTypeForFile(info);
    meta.typeName = mime.comment().isEmpty() ? mime.name() : mime.comment();

    KFileMetaData::ExtractorCollection extractors;
    const auto matched = extractors.fetchExtractors(mime.name());
    if (matched.isEmpty()) {
        return meta;
    }

    KFileMetaData::SimpleExtractionResult result(filePath, mime.name(), KFileMetaData::ExtractionResult::ExtractMetaData);
    for (KFileMetaData::Extractor *extractor : matched) {
        extractor->extract(&result);
    }

    const auto props = result.properties();
    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const KFileMetaData::PropertyInfo propInfo(it.key());
        const QString displayValue = propInfo.formatAsDisplayString(it.value());
        if (!displayValue.isEmpty()) {
            meta.properties.append({propInfo.displayName(), displayValue});
        }
    }

    return meta;
}

class MetadataJob : public ThreadWeaver::Job
{
public:
    MetadataJob(QString filePath,
                QDateTime lastModified,
                AssetMetadataProvider *provider,
                std::function<void(const QString &, const QDateTime &, AssetMetadata)> callback)
        : m_filePath(std::move(filePath))
        , m_lastModified(std::move(lastModified))
        , m_provider(provider)
        , m_callback(std::move(callback))
    {
    }

    void run(ThreadWeaver::JobPointer, ThreadWeaver::Thread *) override
    {
        AssetMetadata meta = extractMetadata(m_filePath);
        if (m_provider == nullptr) {
            return;
        }

        QMetaObject::invokeMethod(
            m_provider,
            [callback = m_callback, path = m_filePath, modified = m_lastModified, meta = std::move(meta)]() mutable {
                callback(path, modified, std::move(meta));
            },
            Qt::QueuedConnection);
    }

private:
    QString m_filePath;
    QDateTime m_lastModified;
    AssetMetadataProvider *m_provider = nullptr;
    std::function<void(const QString &, const QDateTime &, AssetMetadata)> m_callback;
};
} // namespace

AssetMetadataProvider::AssetMetadataProvider(QObject *parent)
    : QObject(parent)
{
}

std::optional<AssetMetadata> AssetMetadataProvider::metadataForFile(const QString &filePath)
{
    const QFileInfo info(filePath);
    if (!info.isFile()) {
        return std::nullopt;
    }

    const QDateTime modified = info.lastModified();
    const auto it = m_cache.constFind(filePath);
    if (it != m_cache.cend() && it->lastModified == modified) {
        return it->metadata;
    }

    if (m_pending.contains(filePath)) {
        return std::nullopt;
    }

    auto *jobManager = JobManager::instance();
    if (jobManager == nullptr) {
        return std::nullopt;
    }

    m_pending.insert(filePath);
    auto callback = [this](const QString &path, const QDateTime &lastModified, AssetMetadata meta) {
        m_pending.remove(path);
        m_cache.insert(path, CacheEntry{lastModified, std::move(meta)});
        Q_EMIT metadataReady(path);
    };

    ThreadWeaver::JobPointer job(new MetadataJob(filePath, modified, this, std::move(callback)));
    jobManager->enqueueJob(job);
    return std::nullopt;
}

std::optional<AssetMetadata> AssetMetadataProvider::cachedMetadata(const QString &filePath) const
{
    const auto it = m_cache.constFind(filePath);
    if (it == m_cache.cend()) {
        return std::nullopt;
    }
    return it->metadata;
}
