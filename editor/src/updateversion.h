// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <optional>

namespace updater
{

struct SemanticVersion {
    int major = 0;
    int minor = 0;
    int patch = 0;
    QString prerelease;

    bool isValid() const
    {
        return major >= 0 && minor >= 0 && patch >= 0;
    }

    QString toString() const;
};

enum class InstallKind {
    WindowsInno,
    WindowsPortable,
    LinuxRpm,
    LinuxDeb,
    Flatpak,
    SourceBuild,
    Unknown,
};

struct InstallInfo {
    InstallKind kind = InstallKind::Unknown;
    QString installRoot;
    QString osId;
    QString osIdLike;

    bool supportsInAppInstall() const;
    QString displayName() const;
};

struct ReleaseInfo {
    QString tagName;
    SemanticVersion version;
    bool isPrerelease = false;
    QUrl releasePageUrl;
    QString assetName;
    QUrl assetDownloadUrl;
    QUrl checksumsDownloadUrl;
    QString notes;
};

std::optional<SemanticVersion> parseVersion(const QString &raw);
int compareVersions(const SemanticVersion &a, const SemanticVersion &b);
bool isNewerVersion(const SemanticVersion &candidate, const SemanticVersion &current);

InstallInfo detectInstallInfo();
InstallInfo detectInstallInfoFromOsRelease(const QString &osReleaseContent, bool isFlatpak, bool isSourceBuild);

QString parseSha256Sums(const QByteArray &text, const QString &fileName);
std::optional<ReleaseInfo> selectBestReleaseFromJson(const QByteArray &json, const QString &channel, const InstallInfo &info);

} // namespace updater
