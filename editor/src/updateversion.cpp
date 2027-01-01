// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "updateversion.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace updater
{

namespace
{

bool isNumericIdentifier(const QString &id)
{
    if (id.isEmpty()) {
        return false;
    }
    for (QChar ch : id) {
        if (!ch.isDigit()) {
            return false;
        }
    }
    return true;
}

int comparePrerelease(const QString &a, const QString &b)
{
    if (a == b) {
        return 0;
    }
    // stable release always sorts newer than a prerelease with the same numeric version
    if (a.isEmpty()) {
        return 1;
    }
    if (b.isEmpty()) {
        return -1;
    }

    const QStringList partsA = a.split(QLatin1Char('.'));
    const QStringList partsB = b.split(QLatin1Char('.'));
    const int count = qMin(partsA.size(), partsB.size());

    for (int i = 0; i < count; ++i) {
        const QString &idA = partsA.at(i);
        const QString &idB = partsB.at(i);
        if (idA == idB) {
            continue;
        }
        const bool numA = isNumericIdentifier(idA);
        const bool numB = isNumericIdentifier(idB);
        if (numA && numB) {
            const qlonglong valA = idA.toLongLong();
            const qlonglong valB = idB.toLongLong();
            return (valA < valB) ? -1 : 1;
        }
        // semver: numeric identifiers have lower precedence than non-numeric ones
        if (numA != numB) {
            return numA ? -1 : 1;
        }
        return (idA < idB) ? -1 : 1;
    }

    if (partsA.size() == partsB.size()) {
        return 0;
    }
    return (partsA.size() < partsB.size()) ? -1 : 1;
}

QString readOsReleaseValue(const QString &content, const QString &key)
{
    const QString prefix = key + QLatin1Char('=');
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (!line.startsWith(prefix)) {
            continue;
        }
        QString value = line.mid(prefix.size()).trimmed();
        if (value.size() >= 2
            && ((value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
                || (value.startsWith(QLatin1Char('\'')) && value.endsWith(QLatin1Char('\''))))) {
            value = value.mid(1, value.size() - 2);
        }
        return value.toLower();
    }
    return {};
}

bool distroMatches(const QString &osId, const QString &osIdLike, const QString &target)
{
    if (osId == target) {
        return true;
    }
    const QStringList likes = osIdLike.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return likes.contains(target);
}

bool assetMatchesInstall(const QString &assetName, InstallKind kind)
{
    const QString lower = assetName.toLower();
    switch (kind) {
    case InstallKind::WindowsInno:
        return lower == QStringLiteral("kaira-setup-x86_64.exe");
    case InstallKind::WindowsPortable:
        return lower == QStringLiteral("kaira-windows-x86_64.zip");
    case InstallKind::LinuxRpm:
        return lower.endsWith(QStringLiteral(".rpm")) && lower.contains(QStringLiteral("x86_64")) && !lower.contains(QStringLiteral("debug"));
    case InstallKind::LinuxDeb:
        return lower.endsWith(QStringLiteral(".deb")) && lower.contains(QStringLiteral("amd64"));
    case InstallKind::Flatpak:
    case InstallKind::SourceBuild:
    case InstallKind::Unknown:
        return false;
    }
    return false;
}

bool isRunningFromSourceTree()
{
#ifdef KAIRA_DEFAULT_SOURCE_DIR
    const QString sourceDir = QString::fromUtf8(KAIRA_DEFAULT_SOURCE_DIR);
    if (sourceDir.isEmpty()) {
        return false;
    }
    const QFileInfo sourceInfo(sourceDir);
    if (!sourceInfo.exists() || !QFileInfo::exists(QDir(sourceDir).filePath(QStringLiteral("CMakeLists.txt")))) {
        return false;
    }
    const QString appPath = QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath();
    const QString canonicalSource = sourceInfo.canonicalFilePath();
    if (!appPath.isEmpty() && !canonicalSource.isEmpty()) {
        return appPath.startsWith(canonicalSource + QLatin1Char('/')) || appPath == canonicalSource;
    }
#endif
    return false;
}

} // namespace

QString SemanticVersion::toString() const
{
    QString out = QStringLiteral("%1.%2.%3").arg(major).arg(minor).arg(patch);
    if (!prerelease.isEmpty()) {
        out += QLatin1Char('-') + prerelease;
    }
    return out;
}

bool InstallInfo::supportsInAppInstall() const
{
    return kind == InstallKind::WindowsInno || kind == InstallKind::LinuxRpm || kind == InstallKind::LinuxDeb;
}

QString InstallInfo::displayName() const
{
    switch (kind) {
    case InstallKind::WindowsInno:
        return i18n("Windows installer");
    case InstallKind::WindowsPortable:
        return i18n("Windows portable archive");
    case InstallKind::LinuxRpm:
        return i18n("Linux RPM (Fedora)");
    case InstallKind::LinuxDeb:
        return i18n("Linux DEB (Ubuntu/Debian)");
    case InstallKind::Flatpak:
        return i18n("Flatpak");
    case InstallKind::SourceBuild:
        return i18n("Source build");
    case InstallKind::Unknown:
        return i18n("System or external install");
    }
    return i18n("System or external install");
}

std::optional<SemanticVersion> parseVersion(const QString &raw)
{
    QString text = raw.trimmed();
    if (text.startsWith(QLatin1Char('v')) || text.startsWith(QLatin1Char('V'))) {
        text.remove(0, 1);
    }

    static const QRegularExpression semverRe(QStringLiteral("^(\\d+)\\.(\\d+)\\.(\\d+)(?:-([0-9A-Za-z.-]+))?(?:\\+[0-9A-Za-z.-]+)?$"));
    const QRegularExpressionMatch match = semverRe.match(text);
    if (!match.hasMatch()) {
        return std::nullopt;
    }

    SemanticVersion ver;
    bool okMajor = false;
    bool okMinor = false;
    bool okPatch = false;
    ver.major = match.captured(1).toInt(&okMajor);
    ver.minor = match.captured(2).toInt(&okMinor);
    ver.patch = match.captured(3).toInt(&okPatch);
    ver.prerelease = match.captured(4);
    if (!okMajor || !okMinor || !okPatch) {
        return std::nullopt;
    }
    return ver;
}

int compareVersions(const SemanticVersion &a, const SemanticVersion &b)
{
    if (a.major != b.major) {
        return (a.major < b.major) ? -1 : 1;
    }
    if (a.minor != b.minor) {
        return (a.minor < b.minor) ? -1 : 1;
    }
    if (a.patch != b.patch) {
        return (a.patch < b.patch) ? -1 : 1;
    }
    return comparePrerelease(a.prerelease, b.prerelease);
}

bool isNewerVersion(const SemanticVersion &candidate, const SemanticVersion &current)
{
    return compareVersions(candidate, current) > 0;
}

InstallInfo detectInstallInfoFromOsRelease(const QString &osReleaseContent, bool isFlatpak, bool isSourceBuild)
{
    InstallInfo info;
    if (isFlatpak) {
        info.kind = InstallKind::Flatpak;
        return info;
    }
    if (isSourceBuild) {
        info.kind = InstallKind::SourceBuild;
        return info;
    }

    info.osId = readOsReleaseValue(osReleaseContent, QStringLiteral("ID"));
    info.osIdLike = readOsReleaseValue(osReleaseContent, QStringLiteral("ID_LIKE"));

    if (distroMatches(info.osId, info.osIdLike, QStringLiteral("fedora"))) {
        info.kind = InstallKind::LinuxRpm;
    } else if (distroMatches(info.osId, info.osIdLike, QStringLiteral("ubuntu")) || distroMatches(info.osId, info.osIdLike, QStringLiteral("debian"))) {
        info.kind = InstallKind::LinuxDeb;
    } else {
        info.kind = InstallKind::Unknown;
    }
    return info;
}

InstallInfo detectInstallInfo()
{
    const bool isSource = isRunningFromSourceTree();

#if defined(Q_OS_WIN)
    InstallInfo info;
    if (isSource) {
        info.kind = InstallKind::SourceBuild;
        return info;
    }

    const QDir appDir(QCoreApplication::applicationDirPath());
    const QString installRoot = QFileInfo(appDir.filePath(QStringLiteral(".."))).absoluteFilePath();
    info.installRoot = installRoot;

    QFile marker(QDir(installRoot).filePath(QStringLiteral("install-info.json")));
    if (marker.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(marker.readAll());
        const QString method = doc.object().value(QStringLiteral("install_method")).toString();
        if (method == QStringLiteral("windows-inno") && QFileInfo(installRoot).isWritable()) {
            info.kind = InstallKind::WindowsInno;
            return info;
        }
    }

    info.kind = InstallKind::WindowsPortable;
    return info;
#elif defined(Q_OS_LINUX)
    const bool isFlatpak = QFileInfo::exists(QStringLiteral("/.flatpak-info"));
    QString osReleaseContent;
    QFile osRelease(QStringLiteral("/etc/os-release"));
    if (osRelease.open(QIODevice::ReadOnly)) {
        osReleaseContent = QString::fromUtf8(osRelease.readAll());
    }
    return detectInstallInfoFromOsRelease(osReleaseContent, isFlatpak, isSource);
#else
    InstallInfo info;
    info.kind = isSource ? InstallKind::SourceBuild : InstallKind::Unknown;
    return info;
#endif
}

QString parseSha256Sums(const QByteArray &text, const QString &fileName)
{
    const QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        // sha256sum emits "<64-hex>  <filename>" or "<64-hex> *<filename>"
        static const QRegularExpression sumRe(QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$"));
        const QRegularExpressionMatch match = sumRe.match(line);
        if (!match.hasMatch()) {
            continue;
        }
        const QString entryName = match.captured(2).trimmed();
        if (entryName == fileName || QFileInfo(entryName).fileName() == fileName) {
            return match.captured(1).toLower();
        }
    }
    return {};
}

std::optional<ReleaseInfo> selectBestReleaseFromJson(const QByteArray &json, const QString &channel, const InstallInfo &info)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isArray()) {
        return std::nullopt;
    }

    const bool allowPrerelease = (channel.compare(QStringLiteral("dev"), Qt::CaseInsensitive) == 0);
    std::optional<ReleaseInfo> best;

    const QJsonArray releases = doc.array();
    for (const QJsonValue &entry : releases) {
        if (!entry.isObject()) {
            continue;
        }
        const QJsonObject obj = entry.toObject();
        if (obj.value(QStringLiteral("draft")).toBool()) {
            continue;
        }
        const bool isPrerelease = obj.value(QStringLiteral("prerelease")).toBool();
        if (isPrerelease && !allowPrerelease) {
            continue;
        }

        const QString tagName = obj.value(QStringLiteral("tag_name")).toString();
        const std::optional<SemanticVersion> version = parseVersion(tagName);
        if (!version.has_value()) {
            continue;
        }

        if (best.has_value() && compareVersions(*version, best->version) <= 0) {
            continue;
        }

        ReleaseInfo candidate;
        candidate.tagName = tagName;
        candidate.version = *version;
        candidate.isPrerelease = isPrerelease;
        candidate.releasePageUrl = QUrl(obj.value(QStringLiteral("html_url")).toString());
        candidate.notes = obj.value(QStringLiteral("body")).toString();

        const QJsonArray assets = obj.value(QStringLiteral("assets")).toArray();
        for (const QJsonValue &assetVal : assets) {
            if (!assetVal.isObject()) {
                continue;
            }
            const QJsonObject assetObj = assetVal.toObject();
            const QString assetName = assetObj.value(QStringLiteral("name")).toString();
            const QUrl downloadUrl(assetObj.value(QStringLiteral("browser_download_url")).toString());
            if (assetName == QStringLiteral("SHA256SUMS.txt")) {
                candidate.checksumsDownloadUrl = downloadUrl;
            } else if (candidate.assetName.isEmpty() && assetMatchesInstall(assetName, info.kind)) {
                candidate.assetName = assetName;
                candidate.assetDownloadUrl = downloadUrl;
            }
        }

        best = candidate;
    }

    return best;
}

} // namespace updater
