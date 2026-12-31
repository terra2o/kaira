// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cppprojecttemplate.h"
#include "projectbuilder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>

#include <iostream>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void writeFile(const QString &path, const QByteArray &content, bool executable = false)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    CHECK(file.write(content) == content.size());
    file.close();
    if (executable) {
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup);
    }
}

void testSanitizeTargetName()
{
    CHECK(ProjectBuilder::sanitizeTargetName(QStringLiteral("My Cool Game!")) == QStringLiteral("my_cool_game"));
    CHECK(ProjectBuilder::sanitizeTargetName(QStringLiteral("123Game")) == QStringLiteral("game_123game"));
    CHECK(ProjectBuilder::sanitizeTargetName(QStringLiteral("___")) == QStringLiteral("kaira_game"));
}

void testBuildDirAndArgs()
{
    kaira::shared::Project project;
    project.name = "Demo Game";

    CHECK(ProjectBuilder::buildDirForProject(QStringLiteral("/tmp/proj"), project, QStringLiteral("Debug")) == QStringLiteral("/tmp/proj/build/debug"));
    CHECK(ProjectBuilder::buildDirForProject(QStringLiteral("/tmp/proj"), project, QStringLiteral("Release")) == QStringLiteral("/tmp/proj/build/release"));

    project.cppBuildDir = "out/cmake";
    CHECK(ProjectBuilder::buildDirForProject(QStringLiteral("/tmp/proj"), project, QStringLiteral("Debug")) == QStringLiteral("/tmp/proj/out/cmake"));

    ProjectBuildOptions options;
    options.buildType = QStringLiteral("RelWithDebInfo");
    options.kairaSourceDir = QStringLiteral("/opt/kaira");
    options.cCompilerPath = QStringLiteral("/usr/bin/clang");
    options.cppCompilerPath = QStringLiteral("/usr/bin/clang++");

    const QStringList cfgArgs = ProjectBuilder::configureArguments(QStringLiteral("/tmp/proj"), QStringLiteral("/tmp/proj/out/cmake"), options);
    CHECK(cfgArgs.contains(QStringLiteral("-S")));
    CHECK(cfgArgs.contains(QStringLiteral("-B")));
    CHECK(cfgArgs.contains(QStringLiteral("-DCMAKE_BUILD_TYPE=RelWithDebInfo")));
    CHECK(cfgArgs.contains(QStringLiteral("-DKAIRA_SOURCE_DIR=/opt/kaira")));
    CHECK(cfgArgs.contains(QStringLiteral("-DCMAKE_C_COMPILER=/usr/bin/clang")));
    CHECK(cfgArgs.contains(QStringLiteral("-DCMAKE_CXX_COMPILER=/usr/bin/clang++")));

    const QStringList buildArgs = ProjectBuilder::buildArguments(QStringLiteral("/tmp/proj/out/cmake"), QStringLiteral("Release"), QStringLiteral("demo_game"));
    CHECK(buildArgs.contains(QStringLiteral("--build")));
    CHECK(buildArgs.contains(QStringLiteral("--config")));
    CHECK(buildArgs.contains(QStringLiteral("Release")));
    CHECK(buildArgs.contains(QStringLiteral("--target")));
    CHECK(buildArgs.contains(QStringLiteral("demo_game")));
    CHECK(buildArgs.contains(QStringLiteral("--parallel")));
}

void testExecutableLookupAndRebuildCheck()
{
    QTemporaryDir tempDir;
    CHECK(tempDir.isValid());

    const QString projDir = tempDir.path();
    const QString buildDir = QDir(projDir).filePath(QStringLiteral("build/debug"));
    const QString srcPath = QDir(projDir).filePath(QStringLiteral("src/main.cpp"));
    writeFile(QDir(projDir).filePath(QStringLiteral("CMakeLists.txt")), cppprojecttemplate::generateCMakeLists(QStringLiteral("demo"), QStringLiteral("demo")));
    writeFile(srcPath, cppprojecttemplate::generateMainCpp(false));

    kaira::shared::Project project;
    project.name = "Demo";
    project.cppTarget = "demo";

    CHECK(ProjectBuilder::findExecutable(projDir, buildDir, project, QStringLiteral("Debug")).isEmpty());
    CHECK(ProjectBuilder::needsRebuild(projDir, buildDir, QString()));

    QThread::msleep(1100);
    const QString exeName = QStringLiteral("demo") + ProjectBuilder::executableSuffix();
    const QString exePath = QDir(buildDir).filePath(exeName);
    writeFile(exePath, QByteArrayLiteral("#!/bin/sh\n"), true);

    CHECK(ProjectBuilder::findExecutable(projDir, buildDir, project, QStringLiteral("Debug")) == QFileInfo(exePath).absoluteFilePath());
    CHECK(!ProjectBuilder::needsRebuild(projDir, buildDir, exePath));

    // a file inside the build directory must not trigger rebuilds
    QThread::msleep(1100);
    writeFile(QDir(buildDir).filePath(QStringLiteral("generated.cpp")), QByteArrayLiteral("int x = 0;\n"));
    CHECK(!ProjectBuilder::needsRebuild(projDir, buildDir, exePath));

    // modifying a project source file must trigger a rebuild
    QThread::msleep(1100);
    writeFile(srcPath, cppprojecttemplate::generateMainCpp(true));
    CHECK(ProjectBuilder::needsRebuild(projDir, buildDir, exePath));
}

void testTemplates()
{
    const QString cmake = QString::fromUtf8(cppprojecttemplate::generateCMakeLists(QStringLiteral("my_game"), QStringLiteral("my_game")));
    CHECK(cmake.contains(QStringLiteral("KAIRA_SOURCE_DIR")));
    CHECK(cmake.contains(QStringLiteral("kaira::runtime")));

    const QString cppOnly = QString::fromUtf8(cppprojecttemplate::generateMainCpp(false));
    CHECK(cppOnly.contains(QStringLiteral("engine.setScriptsEnabled(false);")));

    const QString hybrid = QString::fromUtf8(cppprojecttemplate::generateMainCpp(true));
    CHECK(hybrid.contains(QStringLiteral("engine.setScriptsEnabled(true);")));
}

} // namespace

int main()
{
    testSanitizeTargetName();
    testBuildDirAndArgs();
    testExecutableLookupAndRebuildCheck();
    testTemplates();
    return g_failures == 0 ? 0 : 1;
}
