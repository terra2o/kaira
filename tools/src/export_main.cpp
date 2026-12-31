// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "projectexporter.h"

#include <kaira/shared/project.hpp>
#include <kaira/shared/project_serializer.hpp>

#include <KLocalizedString>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

namespace
{

bool validateProject(const QString &projectDir, QTextStream &err)
{
    const QString projectFile = QDir(projectDir).filePath(QStringLiteral("project.kaira"));
    if (!QFileInfo::exists(projectFile)) {
        err << i18n("Validation failed: missing project.kaira in %1", projectDir) << '\n';
        return false;
    }

    kaira::shared::Project project;
    const auto result = kaira::shared::loadProject(projectFile.toStdString(), project);
    if (!result.ok) {
        err << i18n("Validation failed: could not load %1: %2", projectFile, QString::fromStdString(result.error)) << '\n';
        return false;
    }

    if (!project.entryScene.empty()) {
        const QString scenePath = QDir(projectDir).filePath(QString::fromStdString(project.entryScene));
        if (!QFileInfo::exists(scenePath)) {
            err << i18n("Validation failed: entry scene does not exist: %1", scenePath) << '\n';
            return false;
        }
    }

    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("kaira_export"));
    QCoreApplication::setApplicationVersion(QStringLiteral(KAIRA_VERSION));
    KLocalizedString::setApplicationDomain("kaira");

    QCommandLineParser parser;
    parser.setApplicationDescription(i18n("Package a Kaira project into a .zip or .tar.gz bundle."));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption projectOption({QStringLiteral("p"), QStringLiteral("project")},
                                           i18n("Path to the project directory containing project.kaira."),
                                           i18n("dir"));
    const QCommandLineOption outputOption({QStringLiteral("o"), QStringLiteral("output")}, i18n("Output archive path (.zip, .tar.gz, or .tgz)."), i18n("file"));
    const QCommandLineOption excludeOption(QStringLiteral("exclude"), i18n("Exclude paths containing the given substring (may be repeated)."), i18n("pattern"));
    const QCommandLineOption validateOption(QStringLiteral("validate"), i18n("Validate project.kaira and entry scene before exporting."));
    const QCommandLineOption cookOption(QStringLiteral("cook"), i18n("Serialize project.kaira and .kscene files to cooked binary format inside the archive."));
    const QCommandLineOption progressOption(QStringLiteral("progress"), i18n("Print machine-readable [current/total] progress lines."));

    parser.addOption(projectOption);
    parser.addOption(outputOption);
    parser.addOption(excludeOption);
    parser.addOption(validateOption);
    parser.addOption(cookOption);
    parser.addOption(progressOption);
    parser.process(app);

    QTextStream out(stdout);
    QTextStream err(stderr);

    const QString projectDir = parser.value(projectOption);
    const QString outputPath = parser.value(outputOption);

    if (projectDir.isEmpty() || outputPath.isEmpty()) {
        err << i18n("Both --project and --output are required.") << '\n';
        return 1;
    }

    if (parser.isSet(validateOption) && !validateProject(projectDir, err)) {
        return 2;
    }

    const bool showProgress = parser.isSet(progressOption);
    exporter::ExportOptions options;
    options.projectDir = projectDir;
    options.outputPath = outputPath;
    options.extraExcludes = parser.values(excludeOption);
    options.cookAssets = parser.isSet(cookOption);
    if (showProgress) {
        options.onProgress = [&out](int current, int total, const QString &relativePath) {
            out << '[' << current << '/' << total << "] " << relativePath << '\n';
            out.flush();
        };
    }

    const QString error = exporter::exportProjectBundle(options);
    if (!error.isEmpty()) {
        err << error << '\n';
        return 3;
    }

    out << i18n("Exported game bundle to %1", outputPath) << '\n';
    return 0;
}
