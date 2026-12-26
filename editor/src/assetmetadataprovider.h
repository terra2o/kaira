// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>

#include <optional>

struct AssetMetadata {
    QString typeName;
    qint64 fileSizeBytes = 0;
    QList<QPair<QString, QString>> properties;
};

class AssetMetadataProvider : public QObject
{
    Q_OBJECT

public:
    explicit AssetMetadataProvider(QObject *parent = nullptr);

    /// returns cached metadata if available, or enqueues background extraction.
    std::optional<AssetMetadata> metadataForFile(const QString &filePath);

    /// returns cached metadata without triggering extraction.
    std::optional<AssetMetadata> cachedMetadata(const QString &filePath) const;

Q_SIGNALS:
    void metadataReady(const QString &filePath);

private:
    struct CacheEntry {
        QDateTime lastModified;
        AssetMetadata metadata;
    };

    QHash<QString, CacheEntry> m_cache;
    QSet<QString> m_pending;
};
