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

bool parseTarget(const QString &value, exporter::ExportTarget &outTarget)
{
    const QString lower = value.trimmed().toLower();
    if (lower.isEmpty() || lower == QLatin1String("native")) {
        outTarget = exporter::nativeExportTarget();
        return true;
    }
    if (lower == QLatin1String("linux")) {
        outTarget = exporter::ExportTarget::Linux;
        return true;
    }
    if (lower == QLatin1String("windows") || lower == QLatin1String("win64")) {
        outTarget = exporter::ExportTarget::Windows;
        return true;
    }
    return false;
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
    const QCommandLineOption standaloneOption(QStringLiteral("standalone"),
                                              i18n("Export a standalone directory containing game.zip and the runtime executable."));
    const QCommandLineOption targetOption(QStringLiteral("target"),
                                          i18n("Target platform for standalone runner discovery (native, linux, or windows)."),
                                          i18n("platform"));
    const QCommandLineOption runnerOption(QStringLiteral("runner"), i18n("Path to the runtime executable to bundle in standalone mode."), i18n("file"));
    const QCommandLineOption exeNameOption(QStringLiteral("exe-name"), i18n("Override filename for the bundled executable in standalone mode."), i18n("name"));
    const QCommandLineOption iconOption(QStringLiteral("icon"),
                                        i18n("Override icon image (.ico, .png, .jpeg, .jpg, .bmp, .tga) embedded into Windows standalone executables."),
                                        i18n("file"));
    const QCommandLineOption noEmbedIconOption(QStringLiteral("no-embed-icon"), i18n("Skip embedding a custom icon into Windows standalone executables."));

    parser.addOption(projectOption);
    parser.addOption(outputOption);
    parser.addOption(excludeOption);
    parser.addOption(validateOption);
    parser.addOption(cookOption);
    parser.addOption(progressOption);
    parser.addOption(standaloneOption);
    parser.addOption(targetOption);
    parser.addOption(runnerOption);
    parser.addOption(exeNameOption);
    parser.addOption(iconOption);
    parser.addOption(noEmbedIconOption);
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
    auto progressFn = [&out, showProgress](int current, int total, const QString &relativePath) {
        if (!showProgress) {
            return;
        }
        out << '[' << current << '/' << total << "] " << relativePath << '\n';
        out.flush();
    };

    if (parser.isSet(standaloneOption)) {
        exporter::ExportTarget target = exporter::nativeExportTarget();
        if (parser.isSet(targetOption) && !parseTarget(parser.value(targetOption), target)) {
            err << i18n("Unsupported target platform: %1. Use native, linux, or windows.", parser.value(targetOption)) << '\n';
            return 1;
        }

        QString runnerPath = parser.value(runnerOption);
        if (runnerPath.isEmpty()) {
            runnerPath = exporter::findExportRunner(target);
        }
        if (runnerPath.isEmpty()) {
            err << i18n("Could not locate %1. Pass --runner <path> to specify an executable.", exporter::runnerExecutableNameForTarget(target)) << '\n';
            return 4;
        }

        exporter::StandaloneExportOptions standaloneOptions;
        standaloneOptions.projectDir = projectDir;
        standaloneOptions.outputDir = outputPath;
        standaloneOptions.runnerPath = runnerPath;
        standaloneOptions.executableName = parser.value(exeNameOption);
        const QString rawIcon = parser.value(iconOption).trimmed();
        standaloneOptions.iconPath = rawIcon.isEmpty() ? QString() : QFileInfo(rawIcon).absoluteFilePath();
        standaloneOptions.embedIcon = !parser.isSet(noEmbedIconOption);
        standaloneOptions.extraExcludes = parser.values(excludeOption);
        standaloneOptions.cookAssets = parser.isSet(cookOption);
        standaloneOptions.onProgress = progressFn;

        QString exportedExePath;
        const QString error = exporter::exportStandaloneBundle(standaloneOptions, &exportedExePath);
        if (!error.isEmpty()) {
            err << error << '\n';
            return 3;
        }

        out << i18n("Exported standalone game to %1 (executable: %2)", outputPath, exportedExePath) << '\n';
        return 0;
    }

    exporter::ExportOptions options;
    options.projectDir = projectDir;
    options.outputPath = outputPath;
    options.extraExcludes = parser.values(excludeOption);
    options.cookAssets = parser.isSet(cookOption);
    options.onProgress = progressFn;

    const QString error = exporter::exportProjectBundle(options);
    if (!error.isEmpty()) {
        err << error << '\n';
        return 3;
    }

    out << i18n("Exported game bundle to %1", outputPath) << '\n';
    return 0;
}
