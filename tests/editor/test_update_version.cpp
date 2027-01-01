// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "updateversion.h"

#include <QByteArray>
#include <QString>

#include <iostream>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

void testParseVersion()
{
    const auto v1 = updater::parseVersion(QStringLiteral("v0.105.0"));
    check(v1.has_value(), "parseVersion should accept leading v");
    check(v1->major == 0 && v1->minor == 105 && v1->patch == 0 && v1->prerelease.isEmpty(), "parseVersion should extract major/minor/patch");

    const auto v2 = updater::parseVersion(QStringLiteral("1.2.3-dev.2"));
    check(v2.has_value(), "parseVersion should accept prerelease suffix");
    check(v2->major == 1 && v2->minor == 2 && v2->patch == 3 && v2->prerelease == QStringLiteral("dev.2"), "parseVersion should extract prerelease suffix");

    const auto v3 = updater::parseVersion(QStringLiteral("0.105.0+build.42"));
    check(v3.has_value() && v3->prerelease.isEmpty(), "parseVersion should ignore build metadata");

    check(!updater::parseVersion(QStringLiteral("not-a-version")).has_value(), "parseVersion should reject invalid string");
    check(!updater::parseVersion(QStringLiteral("1.2")).has_value(), "parseVersion should reject incomplete version");
}

void testCompareVersions()
{
    const auto dev = *updater::parseVersion(QStringLiteral("v0.105.0-dev"));
    const auto stable = *updater::parseVersion(QStringLiteral("v0.105.0"));
    const auto nextDev = *updater::parseVersion(QStringLiteral("v0.105.1-dev"));
    const auto alpha1 = *updater::parseVersion(QStringLiteral("1.0.0-alpha.1"));
    const auto alpha2 = *updater::parseVersion(QStringLiteral("1.0.0-alpha.2"));
    const auto alpha10 = *updater::parseVersion(QStringLiteral("1.0.0-alpha.10"));
    const auto beta = *updater::parseVersion(QStringLiteral("1.0.0-beta.1"));

    check(updater::isNewerVersion(stable, dev), "stable release should be newer than prerelease of same version");
    check(!updater::isNewerVersion(dev, stable), "prerelease should not be newer than stable release of same version");
    check(updater::isNewerVersion(nextDev, stable), "next patch prerelease should be newer than previous stable");
    check(updater::compareVersions(alpha1, alpha2) < 0, "alpha.1 should sort before alpha.2");
    check(updater::compareVersions(alpha2, alpha10) < 0, "alpha.2 should sort before alpha.10 numerically");
    check(updater::compareVersions(alpha10, beta) < 0, "alpha should sort before beta");
    check(updater::compareVersions(stable, stable) == 0, "identical versions should compare equal");
}

void testParseSha256Sums()
{
    const QString expectedWin = QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    const QString expectedRpm = QStringLiteral("fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210");
    const QByteArray payload = (expectedWin + QStringLiteral("  kaira-setup-x86_64.exe\r\n") + expectedRpm.toUpper()
                                + QStringLiteral(" *release-assets/kaira-0.105.0-1.fc43.x86_64.rpm\n"))
                                   .toUtf8();

    check(updater::parseSha256Sums(payload, QStringLiteral("kaira-setup-x86_64.exe")) == expectedWin, "should parse CRLF sha256sum entry");
    check(updater::parseSha256Sums(payload, QStringLiteral("kaira-0.105.0-1.fc43.x86_64.rpm")) == expectedRpm,
          "should parse binary-mode sha256sum entry and lowercase hex");
    check(updater::parseSha256Sums(payload, QStringLiteral("missing.deb")).isEmpty(), "should return empty for missing checksum entry");
}

void testDetectOsRelease()
{
    const auto fedora = updater::detectInstallInfoFromOsRelease(QStringLiteral("NAME=\"Fedora Linux\"\nID=fedora\n"), false, false);
    check(fedora.kind == updater::InstallKind::LinuxRpm, "fedora os-release should map to LinuxRpm");

    const auto ubuntu = updater::detectInstallInfoFromOsRelease(QStringLiteral("ID=ubuntu\nID_LIKE=debian\n"), false, false);
    check(ubuntu.kind == updater::InstallKind::LinuxDeb, "ubuntu os-release should map to LinuxDeb");

    const auto mint = updater::detectInstallInfoFromOsRelease(QStringLiteral("ID=linuxmint\nID_LIKE=\"ubuntu debian\"\n"), false, false);
    check(mint.kind == updater::InstallKind::LinuxDeb, "debian/ubuntu derivative should map to LinuxDeb");

    const auto flatpak = updater::detectInstallInfoFromOsRelease(QStringLiteral("ID=fedora\n"), true, false);
    check(flatpak.kind == updater::InstallKind::Flatpak, "flatpak marker should override os-release");

    const auto source = updater::detectInstallInfoFromOsRelease(QStringLiteral("ID=fedora\n"), false, true);
    check(source.kind == updater::InstallKind::SourceBuild, "source tree flag should override os-release");
}

void testSelectBestRelease()
{
    const QByteArray releasesJson = QByteArrayLiteral(R"([
  {
    "tag_name": "v0.107.0-dev",
    "draft": true,
    "prerelease": true,
    "html_url": "https://github.com/terra2o/kaira/releases/tag/v0.107.0-dev",
    "assets": []
  },
  {
    "tag_name": "v0.106.0-dev",
    "draft": false,
    "prerelease": true,
    "html_url": "https://github.com/terra2o/kaira/releases/tag/v0.106.0-dev",
    "assets": [
      { "name": "kaira-setup-x86_64.exe", "browser_download_url": "https://example.invalid/kaira-setup-x86_64.exe" },
      { "name": "kaira-0.106.0-1.fc43.x86_64.rpm", "browser_download_url": "https://example.invalid/kaira-0.106.0-1.fc43.x86_64.rpm" },
      { "name": "kaira_0.106.0-1_amd64.deb", "browser_download_url": "https://example.invalid/kaira_0.106.0-1_amd64.deb" },
      { "name": "SHA256SUMS.txt", "browser_download_url": "https://example.invalid/SHA256SUMS.txt" }
    ]
  },
  {
    "tag_name": "v0.105.0",
    "draft": false,
    "prerelease": false,
    "html_url": "https://github.com/terra2o/kaira/releases/tag/v0.105.0",
    "assets": [
      { "name": "kaira-setup-x86_64.exe", "browser_download_url": "https://example.invalid/stable/kaira-setup-x86_64.exe" },
      { "name": "SHA256SUMS.txt", "browser_download_url": "https://example.invalid/stable/SHA256SUMS.txt" }
    ]
  }
])");

    updater::InstallInfo winInfo;
    winInfo.kind = updater::InstallKind::WindowsInno;
    const auto winDev = updater::selectBestReleaseFromJson(releasesJson, QStringLiteral("dev"), winInfo);
    check(winDev.has_value() && winDev->tagName == QStringLiteral("v0.106.0-dev"), "dev channel should skip drafts and pick highest prerelease");
    check(winDev->assetName == QStringLiteral("kaira-setup-x86_64.exe"), "WindowsInno should match setup exe");
    check(winDev->checksumsDownloadUrl.isValid(), "release should carry SHA256SUMS.txt URL");

    const auto winStable = updater::selectBestReleaseFromJson(releasesJson, QStringLiteral("stable"), winInfo);
    check(winStable.has_value() && winStable->tagName == QStringLiteral("v0.105.0"), "stable channel should skip prereleases");

    updater::InstallInfo rpmInfo;
    rpmInfo.kind = updater::InstallKind::LinuxRpm;
    const auto rpmDev = updater::selectBestReleaseFromJson(releasesJson, QStringLiteral("dev"), rpmInfo);
    check(rpmDev.has_value() && rpmDev->assetName == QStringLiteral("kaira-0.106.0-1.fc43.x86_64.rpm"), "LinuxRpm should match x86_64 rpm");

    updater::InstallInfo debInfo;
    debInfo.kind = updater::InstallKind::LinuxDeb;
    const auto debDev = updater::selectBestReleaseFromJson(releasesJson, QStringLiteral("dev"), debInfo);
    check(debDev.has_value() && debDev->assetName == QStringLiteral("kaira_0.106.0-1_amd64.deb"), "LinuxDeb should match amd64 deb");
}

} // namespace

int main()
{
    testParseVersion();
    testCompareVersions();
    testParseSha256Sums();
    testDetectOsRelease();
    testSelectBestRelease();

    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    return 0;
}
