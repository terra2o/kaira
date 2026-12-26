// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDateTime>
#include <QHash>
#include <QIcon>
#include <QObject>
#include <QSet>
#include <QString>

class ThumbnailProvider : public QObject
{
    Q_OBJECT

public:
    explicit ThumbnailProvider(int iconSize = 24, QObject *parent = nullptr);

    /// returns a cached thumbnail icon if available, or enqueues background decoding.
    QIcon thumbnailForFile(const QString &filePath);

    static bool isImageFile(const QString &filePath);

Q_SIGNALS:
    void thumbnailReady(const QString &filePath);

private:
    struct CacheEntry {
        QDateTime lastModified;
        QIcon icon;
    };

    int m_iconSize = 24;
    QHash<QString, CacheEntry> m_cache;
    QSet<QString> m_pending;
};
