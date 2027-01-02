// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <cstdint>

namespace winpeicon
{

struct IconImage {
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t planes = 1;
    uint16_t bitCount = 32;
    uint8_t colorCount = 0;
    QByteArray data;
};

/// loads icon frames from a .ico file verbatim, or rasterizes a PNG/JPEG/BMP/etc. image
/// into standard Windows PNG-encoded icon sizes (16..256).
/// returns an empty string on success or an error message on failure.
QString loadIconEntries(const QString &iconPath, QList<IconImage> &outEntries);

/// serializes icon entries into a standalone .ico file buffer.
QByteArray buildIcoBytes(const QList<IconImage> &entries);

/// builds the RT_GROUP_ICON resource payload referencing RT_ICON IDs starting at firstIconId.
QByteArray buildGroupIconResource(const QList<IconImage> &entries, uint16_t firstIconId = 1);

/// embeds iconPath into the RT_ICON / RT_GROUP_ICON resources of a Windows PE executable.
/// preserves non-icon resources (such as manifests and version info).
/// returns an empty string on success or an error message on failure.
QString embedIconInWindowsExecutable(const QString &exePath, const QString &iconPath);

} // namespace winpeicon
