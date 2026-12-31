// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "projectexporter.h"

#include <kaira/shared/project_binary_serializer.hpp>
#include <kaira/shared/project_serializer.hpp>
#include <kaira/shared/scene_binary_serializer.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KZip>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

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

    return g_failures == 0 ? 0 : 1;
}
