// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "projectexporter.h"
#include "winpeicon.h"

#include <kaira/shared/project_binary_serializer.hpp>
#include <kaira/shared/project_serializer.hpp>
#include <kaira/shared/scene_binary_serializer.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KZip>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>

#include <cstring>

#include <cstdint>
#include <iostream>
#include <vector>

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

bool writeSampleProject(const QString &projectDir)
{
    QDir().mkpath(QDir(projectDir).filePath(QStringLiteral("scenes")));

    kaira::shared::Project project;
    project.name = "My Test Game!";
    project.entryScene = "scenes/main.kscene";
    if (!kaira::shared::saveProject(project, QDir(projectDir).filePath(QStringLiteral("project.kaira")).toStdString()).ok) {
        return false;
    }

    kaira::shared::Scene scene;
    scene.name = "Main";
    scene.createEntity("Player");
    return kaira::shared::saveScene(scene, QDir(projectDir).filePath(QStringLiteral("scenes/main.kscene")).toStdString()).ok;
}

QByteArray buildSyntheticPe64WithoutRsrc()
{
    // minimal PE32+ image with one .text section and room for a new .rsrc section header
    QByteArray pe(0x400, '\0');
    auto *b = reinterpret_cast<uint8_t *>(pe.data());
    auto putU16 = [&](int off, uint16_t v) {
        b[off] = static_cast<uint8_t>(v & 0xFFu);
        b[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    };
    auto putU32 = [&](int off, uint32_t v) {
        b[off] = static_cast<uint8_t>(v & 0xFFu);
        b[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        b[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        b[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };

    b[0] = 'M';
    b[1] = 'Z';
    putU32(0x3C, 0x80);

    const int peOff = 0x80;
    std::memcpy(b + peOff, "PE\0\0", 4);
    putU16(peOff + 4, 0x8664); // AMD64
    putU16(peOff + 6, 1); // NumberOfSections
    putU16(peOff + 20, 0xF0); // SizeOfOptionalHeader

    const int optOff = peOff + 24;
    putU16(optOff, 0x020B); // PE32+
    putU32(optOff + 32, 0x1000); // SectionAlignment
    putU32(optOff + 36, 0x200); // FileAlignment
    putU32(optOff + 56, 0x2000); // SizeOfImage
    putU32(optOff + 60, 0x200); // SizeOfHeaders
    putU32(optOff + 108, 16); // NumberOfRvaAndSizes

    const int secOff = optOff + 0xF0;
    std::memcpy(b + secOff, ".text", 5);
    putU32(secOff + 8, 0x200); // VirtualSize
    putU32(secOff + 12, 0x1000); // VirtualAddress
    putU32(secOff + 16, 0x200); // SizeOfRawData
    putU32(secOff + 20, 0x200); // PointerToRawData
    putU32(secOff + 36, 0x60000020);
    return pe;
}

uint16_t readU16Le(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readU32Le(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void writeU16Le(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void writeU32Le(uint8_t *p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

struct ParsedPeResource {
    uint32_t typeId = 0;
    uint32_t nameId = 0;
    uint32_t langId = 0;
    QByteArray data;
};

bool collectPeIdResources(const QByteArray &pe, std::vector<ParsedPeResource> &outResources)
{
    outResources.clear();
    const auto *base = reinterpret_cast<const uint8_t *>(pe.constData());
    const uint32_t peOff = readU32Le(base + 0x3C);
    const uint16_t numSections = readU16Le(base + peOff + 6);
    const uint16_t optSize = readU16Le(base + peOff + 20);
    const uint32_t optOff = peOff + 24;
    const uint32_t dataDirOff = optOff + 112;
    const uint32_t rsrcRva = readU32Le(base + dataDirOff + 2 * 8);
    if (rsrcRva == 0) {
        return false;
    }

    const uint32_t secTableOff = optOff + optSize;
    uint32_t rsrcRawOff = 0;
    uint32_t rsrcSecRva = 0;
    uint32_t rsrcRawSize = 0;
    bool found = false;
    for (uint16_t i = 0; i < numSections; ++i) {
        const uint8_t *sh = base + secTableOff + i * 40;
        const uint32_t vs = readU32Le(sh + 8);
        const uint32_t va = readU32Le(sh + 12);
        const uint32_t rs = readU32Le(sh + 16);
        const uint32_t ro = readU32Le(sh + 20);
        if (rsrcRva >= va && rsrcRva < va + std::max(vs, rs)) {
            rsrcSecRva = va;
            rsrcRawOff = ro;
            rsrcRawSize = rs;
            found = true;
            break;
        }
    }
    if (!found || static_cast<uint64_t>(rsrcRawOff) + rsrcRawSize > static_cast<uint64_t>(pe.size())) {
        return false;
    }

    const uint8_t *rsrcBase = base + rsrcRawOff;
    const uint32_t rootOff = rsrcRva - rsrcSecRva;
    const uint16_t typeCount = readU16Le(rsrcBase + rootOff + 12) + readU16Le(rsrcBase + rootOff + 14);
    for (uint16_t ti = 0; ti < typeCount; ++ti) {
        const uint8_t *te = rsrcBase + rootOff + 16 + ti * 8;
        const uint32_t typeId = readU32Le(te);
        const uint32_t nameDirOff = readU32Le(te + 4) & 0x7FFFFFFFu;
        const uint16_t nameCount = readU16Le(rsrcBase + nameDirOff + 12) + readU16Le(rsrcBase + nameDirOff + 14);
        for (uint16_t ni = 0; ni < nameCount; ++ni) {
            const uint8_t *ne = rsrcBase + nameDirOff + 16 + ni * 8;
            const uint32_t nameId = readU32Le(ne);
            const uint32_t langDirOff = readU32Le(ne + 4) & 0x7FFFFFFFu;
            const uint16_t langCount = readU16Le(rsrcBase + langDirOff + 12) + readU16Le(rsrcBase + langDirOff + 14);
            for (uint16_t li = 0; li < langCount; ++li) {
                const uint8_t *le = rsrcBase + langDirOff + 16 + li * 8;
                const uint32_t langId = readU32Le(le);
                const uint32_t dataEntryOff = readU32Le(le + 4);
                const uint32_t dataRva = readU32Le(rsrcBase + dataEntryOff);
                const uint32_t dataSize = readU32Le(rsrcBase + dataEntryOff + 4);
                const uint32_t fileOff = rsrcRawOff + (dataRva - rsrcSecRva);
                if (static_cast<uint64_t>(fileOff) + dataSize > static_cast<uint64_t>(pe.size())) {
                    return false;
                }
                outResources.push_back({typeId, nameId, langId, pe.mid(static_cast<qsizetype>(fileOff), static_cast<qsizetype>(dataSize))});
            }
        }
    }
    return true;
}

QByteArray buildSyntheticPe64WithManifest(const QByteArray &manifestBytes)
{
    QByteArray pe = buildSyntheticPe64WithoutRsrc();
    const uint32_t rsrcRva = 0x2000;
    const uint32_t rsrcRawOff = 0x400;

    // 3-level directory (24 bytes each): root -> type 24 -> name 1 -> lang 1033 -> data entry (16 bytes) -> payload
    QByteArray rsrc(88, '\0');
    auto *r = reinterpret_cast<uint8_t *>(rsrc.data());
    writeU16Le(r + 14, 1);
    writeU32Le(r + 16, 24);
    writeU32Le(r + 20, 0x80000000u | 24u);

    writeU16Le(r + 24 + 14, 1);
    writeU32Le(r + 24 + 16, 1);
    writeU32Le(r + 24 + 20, 0x80000000u | 48u);

    writeU16Le(r + 48 + 14, 1);
    writeU32Le(r + 48 + 16, 1033);
    writeU32Le(r + 48 + 20, 72u);

    writeU32Le(r + 72, rsrcRva + 88u);
    writeU32Le(r + 76, static_cast<uint32_t>(manifestBytes.size()));
    rsrc.append(manifestBytes);

    const uint32_t virtSize = static_cast<uint32_t>(rsrc.size());
    const uint32_t rawSize = (virtSize + 0x1FFu) & ~0x1FFu;
    rsrc.append(static_cast<qsizetype>(rawSize - virtSize), '\0');
    pe.append(rsrc);

    auto *b = reinterpret_cast<uint8_t *>(pe.data());
    const int peOff = 0x80;
    const int optOff = peOff + 24;
    writeU16Le(b + peOff + 6, 2);
    writeU32Le(b + optOff + 56, 0x3000);
    writeU32Le(b + optOff + 112 + 2 * 8, rsrcRva);
    writeU32Le(b + optOff + 112 + 2 * 8 + 4, virtSize);

    const int secOff = optOff + 0xF0 + 40;
    std::memcpy(b + secOff, ".rsrc", 5);
    writeU32Le(b + secOff + 8, virtSize);
    writeU32Le(b + secOff + 12, rsrcRva);
    writeU32Le(b + secOff + 16, rawSize);
    writeU32Le(b + secOff + 20, rsrcRawOff);
    writeU32Le(b + secOff + 36, 0x40000040u);
    return pe;
}

bool readZipEntry(const KArchiveDirectory *root, const QString &path, std::vector<std::uint8_t> &outBytes)
{
    const KArchiveEntry *entry = root->entry(path);
    if (entry == nullptr || !entry->isFile()) {
        return false;
    }
    const auto *file = static_cast<const KArchiveFile *>(entry);
    const QByteArray data = file->data();
    outBytes.assign(reinterpret_cast<const std::uint8_t *>(data.constData()), reinterpret_cast<const std::uint8_t *>(data.constData()) + data.size());
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    QTemporaryDir tempDir;
    check(tempDir.isValid(), "temporary directory must be valid");

    const QString projectDir = tempDir.filePath(QStringLiteral("project"));
    check(writeSampleProject(projectDir), "failed to write sample project");

    // 1. cooked archive export
    {
        const QString zipPath = tempDir.filePath(QStringLiteral("cooked.zip"));
        exporter::ExportOptions options;
        options.projectDir = projectDir;
        options.outputPath = zipPath;
        options.cookAssets = true;

        const QString err = exporter::exportProjectBundle(options);
        check(err.isEmpty(), "cooked exportProjectBundle should succeed");

        KZip zip(zipPath);
        check(zip.open(QIODevice::ReadOnly), "cooked zip should open");
        const KArchiveDirectory *root = zip.directory();
        check(root != nullptr, "cooked zip root should exist");
        check(root->entry(QStringLiteral("project.kairab")) != nullptr, "cooked zip should contain project.kairab");
        check(root->entry(QStringLiteral("scenes/main.ksceneb")) != nullptr, "cooked zip should contain scenes/main.ksceneb");
        check(root->entry(QStringLiteral("project.kaira")) == nullptr, "cooked zip should omit plain-text project.kaira");
        check(root->entry(QStringLiteral("scenes/main.kscene")) == nullptr, "cooked zip should omit plain-text scenes/main.kscene");

        std::vector<std::uint8_t> projectBytes;
        check(readZipEntry(root, QStringLiteral("project.kairab"), projectBytes), "read project.kairab bytes");
        kaira::shared::Project loadedProject;
        check(kaira::shared::loadProjectBinaryFromBytes(projectBytes, loadedProject).ok, "cooked project.kairab should deserialize");
        check(loadedProject.name == "My Test Game!", "deserialized project name mismatch");

        std::vector<std::uint8_t> sceneBytes;
        check(readZipEntry(root, QStringLiteral("scenes/main.ksceneb"), sceneBytes), "read scenes/main.ksceneb bytes");
        kaira::shared::Scene loadedScene;
        check(kaira::shared::loadSceneBinaryFromBytes(sceneBytes, loadedScene).ok, "cooked scenes/main.ksceneb should deserialize");
        check(loadedScene.entities.size() == 1, "deserialized scene entity count mismatch");
        zip.close();
    }

    // 2. uncooked archive export keeps plain text
    {
        const QString zipPath = tempDir.filePath(QStringLiteral("plain.zip"));
        exporter::ExportOptions options;
        options.projectDir = projectDir;
        options.outputPath = zipPath;
        options.cookAssets = false;

        const QString err = exporter::exportProjectBundle(options);
        check(err.isEmpty(), "uncooked exportProjectBundle should succeed");

        KZip zip(zipPath);
        check(zip.open(QIODevice::ReadOnly), "uncooked zip should open");
        const KArchiveDirectory *root = zip.directory();
        check(root->entry(QStringLiteral("project.kaira")) != nullptr, "uncooked zip should contain project.kaira");
        check(root->entry(QStringLiteral("scenes/main.kscene")) != nullptr, "uncooked zip should contain scenes/main.kscene");
        check(root->entry(QStringLiteral("project.kairab")) == nullptr, "uncooked zip should not contain project.kairab");
        zip.close();
    }

    // 3. sanitizeExecutableName preserves .exe when targeting Windows
    check(exporter::sanitizeExecutableName(QStringLiteral("My Test Game!")) == QStringLiteral("my_test_game")
              || exporter::sanitizeExecutableName(QStringLiteral("My Test Game!")) == QStringLiteral("my_test_game.exe"),
          "sanitized name format");
    check(exporter::sanitizeExecutableName(QStringLiteral("My Game"), QStringLiteral("/tmp/kaira_runtime_runner.exe")) == QStringLiteral("my_game.exe"),
          "windows runner should preserve .exe suffix");

    // 4. standalone export copies pack and executable with permissions
    {
        const QString fakeRunnerPath = tempDir.filePath(QStringLiteral("fake_runner"));
        {
            QFile runner(fakeRunnerPath);
            check(runner.open(QIODevice::WriteOnly), "create fake runner");
            runner.write("#!/bin/sh\nexit 0\n");
            runner.close();
            runner.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }

        const QString outDir = tempDir.filePath(QStringLiteral("standalone_out"));
        exporter::StandaloneExportOptions options;
        options.projectDir = projectDir;
        options.outputDir = outDir;
        options.runnerPath = fakeRunnerPath;
        options.cookAssets = true;

        QString exportedExePath;
        const QString err = exporter::exportStandaloneBundle(options, &exportedExePath);
        check(err.isEmpty(), "exportStandaloneBundle should succeed");
        check(QFileInfo::exists(QDir(outDir).filePath(QStringLiteral("game.zip"))), "standalone output should contain game.zip");
        check(!exportedExePath.isEmpty() && QFileInfo::exists(exportedExePath), "standalone output should contain copied executable");
#ifndef Q_OS_WIN
        const QFileInfo exeInfo(exportedExePath);
        check(exeInfo.isExecutable(), "copied executable should retain executable permission on Unix");
#endif
    }

    // 5. standalone export inside projectDir must not pack previous exports or itself
    {
        const QString fakeRunnerPath = tempDir.filePath(QStringLiteral("fake_runner"));
        const QString nestedOutDir = QDir(projectDir).filePath(QStringLiteral("dist_out"));
        exporter::StandaloneExportOptions options;
        options.projectDir = projectDir;
        options.outputDir = nestedOutDir;
        options.runnerPath = fakeRunnerPath;
        options.cookAssets = true;

        QString exportedExePath;
        check(exporter::exportStandaloneBundle(options, &exportedExePath).isEmpty(), "first nested standalone export should succeed");
        check(exporter::exportStandaloneBundle(options, &exportedExePath).isEmpty(), "second nested standalone export should succeed");

        KZip zip(QDir(nestedOutDir).filePath(QStringLiteral("game.zip")));
        check(zip.open(QIODevice::ReadOnly), "nested game.zip should open");
        const KArchiveDirectory *root = zip.directory();
        check(root->entry(QStringLiteral("dist_out")) == nullptr, "game.zip must not contain its own output directory");
        check(root->entry(QStringLiteral("dist_out/my_test_game")) == nullptr, "game.zip must not contain the bundled executable");
        zip.close();
    }

    // 6. standalone export rejects missing runner
    {
        exporter::StandaloneExportOptions options;
        options.projectDir = projectDir;
        options.outputDir = tempDir.filePath(QStringLiteral("standalone_fail"));
        options.runnerPath = tempDir.filePath(QStringLiteral("does_not_exist"));

        const QString err = exporter::exportStandaloneBundle(options);
        check(!err.isEmpty(), "exportStandaloneBundle should fail when runner is missing");
    }

    // 7. winpeicon loads PNG/ICO and embeds icons into a PE32+ executable
    {
        const QString pngPath = tempDir.filePath(QStringLiteral("test_icon.png"));
        QImage iconImg(64, 64, QImage::Format_RGBA8888);
        iconImg.fill(QColor(0x35, 0xB1, 0xB0, 0xFF));
        check(iconImg.save(pngPath, "PNG"), "save synthetic PNG icon");

        QList<winpeicon::IconImage> pngEntries;
        check(winpeicon::loadIconEntries(pngPath, pngEntries).isEmpty(), "loadIconEntries should decode PNG");
        check(pngEntries.size() == 7, "PNG icon should generate 7 standard Windows sizes");

        const QByteArray icoBytes = winpeicon::buildIcoBytes(pngEntries);
        const QString icoPath = tempDir.filePath(QStringLiteral("test_icon.ico"));
        {
            QFile icoFile(icoPath);
            check(icoFile.open(QIODevice::WriteOnly), "open synthetic ICO for writing");
            icoFile.write(icoBytes);
            icoFile.close();
        }

        QList<winpeicon::IconImage> icoEntries;
        check(winpeicon::loadIconEntries(icoPath, icoEntries).isEmpty(), "loadIconEntries should parse ICO");
        check(icoEntries.size() == 7, "parsed ICO should contain 7 frames");

        const QByteArray groupRes = winpeicon::buildGroupIconResource(icoEntries, 1);
        check(groupRes.size() == 6 + 7 * 14, "RT_GROUP_ICON resource size mismatch");

#ifndef Q_OS_WIN
        const QString pePath = tempDir.filePath(QStringLiteral("synthetic.exe"));
        {
            QFile peFile(pePath);
            check(peFile.open(QIODevice::WriteOnly), "write synthetic PE");
            peFile.write(buildSyntheticPe64WithoutRsrc());
            peFile.close();
        }

        check(winpeicon::embedIconInWindowsExecutable(pePath, pngPath).isEmpty(), "embedIconInWindowsExecutable should succeed on PE32+");
        // second embed exercises the in-place .rsrc replacement path
        check(winpeicon::embedIconInWindowsExecutable(pePath, icoPath).isEmpty(), "second embedIconInWindowsExecutable should reuse .rsrc");

        QFile patchedPe(pePath);
        check(patchedPe.open(QIODevice::ReadOnly), "read patched PE");
        const QByteArray patched = patchedPe.readAll();
        check(patched.size() > 0x400, "patched PE should grow to include .rsrc section");
        check(patched.mid(0x80 + 24 + 0xF0 + 40, 5) == ".rsrc", "patched PE should contain .rsrc section header");
        check(static_cast<uint8_t>(patched.at(0x80 + 6)) == 2, "patched PE should report 2 sections");
        patchedPe.close();

        std::vector<ParsedPeResource> resources;
        check(collectPeIdResources(patched, resources), "collectPeIdResources should parse patched PE");
        int iconCount = 0;
        int groupCount = 0;
        for (const auto &res : resources) {
            if (res.typeId == 3) {
                ++iconCount;
            } else if (res.typeId == 14) {
                ++groupCount;
                check(res.data.size() == 6 + 7 * 14, "patched RT_GROUP_ICON payload size mismatch");
            }
        }
        check(iconCount == 7, "patched PE should contain 7 RT_ICON entries");
        check(groupCount == 1, "patched PE should contain 1 RT_GROUP_ICON entry");

        // preserve non-icon resources (RT_MANIFEST) and trailing overlay bytes
        const QByteArray manifestPayload("<assembly manifestVersion=\"1.0\"/>");
        const QByteArray overlayBytes("KAIRA_TEST_OVERLAY");
        const QString manifestPePath = tempDir.filePath(QStringLiteral("manifest_overlay.exe"));
        {
            QFile peFile(manifestPePath);
            check(peFile.open(QIODevice::WriteOnly), "write manifest PE");
            peFile.write(buildSyntheticPe64WithManifest(manifestPayload));
            peFile.write(overlayBytes);
            peFile.close();
        }
        check(winpeicon::embedIconInWindowsExecutable(manifestPePath, pngPath).isEmpty(), "embedIconInWindowsExecutable should preserve manifest and overlay");
        QFile manifestPatched(manifestPePath);
        check(manifestPatched.open(QIODevice::ReadOnly), "read manifest patched PE");
        const QByteArray manifestBytesOut = manifestPatched.readAll();
        manifestPatched.close();
        check(manifestBytesOut.contains(overlayBytes), "trailing overlay bytes should be preserved");
        std::vector<ParsedPeResource> manifestResources;
        check(collectPeIdResources(manifestBytesOut, manifestResources), "parse manifest patched PE resources");
        bool sawManifest = false;
        for (const auto &res : manifestResources) {
            if (res.typeId == 24 && res.nameId == 1 && res.langId == 1033) {
                sawManifest = (res.data == manifestPayload);
            }
        }
        check(sawManifest, "RT_MANIFEST resource should survive icon embedding unchanged");

        // reject malformed PEs: missing resource data directory or truncated optional header
        const QString noDirPePath = tempDir.filePath(QStringLiteral("no_rsrc_dir.exe"));
        {
            QByteArray badPe = buildSyntheticPe64WithoutRsrc();
            writeU32Le(reinterpret_cast<uint8_t *>(badPe.data()) + 0x80 + 24 + 108, 2);
            QFile peFile(noDirPePath);
            check(peFile.open(QIODevice::WriteOnly), "write no-rsrc-dir PE");
            peFile.write(badPe);
            peFile.close();
        }
        check(!winpeicon::embedIconInWindowsExecutable(noDirPePath, pngPath).isEmpty(), "should reject PE without resource data directory");

        const QString truncOptPePath = tempDir.filePath(QStringLiteral("trunc_opt.exe"));
        {
            QByteArray badPe = buildSyntheticPe64WithoutRsrc();
            writeU16Le(reinterpret_cast<uint8_t *>(badPe.data()) + 0x80 + 20, 112);
            QFile peFile(truncOptPePath);
            check(peFile.open(QIODevice::WriteOnly), "write truncated-opt-header PE");
            peFile.write(badPe);
            peFile.close();
        }
        check(!winpeicon::embedIconInWindowsExecutable(truncOptPePath, pngPath).isEmpty(), "should reject PE with truncated data directory");

        // reject corrupt existing .rsrc instead of silently wiping resources
        const QString corruptRsrcPePath = tempDir.filePath(QStringLiteral("corrupt_rsrc.exe"));
        {
            QByteArray badPe = buildSyntheticPe64WithManifest(manifestPayload);
            // corrupt root directory entry count to exceed .rsrc bounds
            writeU16Le(reinterpret_cast<uint8_t *>(badPe.data()) + 0x400 + 14, 500);
            QFile peFile(corruptRsrcPePath);
            check(peFile.open(QIODevice::WriteOnly), "write corrupt-rsrc PE");
            peFile.write(badPe);
            peFile.close();
        }
        check(!winpeicon::embedIconInWindowsExecutable(corruptRsrcPePath, pngPath).isEmpty(), "should reject PE with corrupt .rsrc tree");
#endif
    }

    return g_failures == 0 ? 0 : 1;
}
