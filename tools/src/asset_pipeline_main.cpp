// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <KLocalizedString>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

namespace
{

struct PipelineOptions {
    QString projectDir;
    QString outputDir;
    bool force = false;
    bool showProgress = false;
};

struct AssetEntry {
    QString absolutePath;
    QString relativePath;
};

bool isExcludedDir(const QString &relativePath)
{
    static const QSet<QString> excluded = {
        QStringLiteral(".git"),
        QStringLiteral("build"),
        QStringLiteral(".cache"),
    };

    const QStringList parts = relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (excluded.contains(part)) {
            return true;
        }
    }
    return false;
}

QList<AssetEntry> findAssets(const QString &projectDir, const QSet<QString> &extensions)
{
    QList<AssetEntry> result;
    const QDir root(projectDir);
    QDirIterator it(projectDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);

    while (it.hasNext()) {
        const QString absolutePath = it.next();
        const QFileInfo info(absolutePath);
        const QString relativePath = QDir::cleanPath(root.relativeFilePath(absolutePath));

        if (isExcludedDir(relativePath)) {
            continue;
        }

        if (extensions.contains(info.suffix().toLower())) {
            result.append({info.absoluteFilePath(), relativePath});
        }
    }

    return result;
}

bool needsRebuild(const QString &sourcePath, const QString &destPath, bool force)
{
    if (force || !QFileInfo::exists(destPath)) {
        return true;
    }

    const QFileInfo srcInfo(sourcePath);
    const QFileInfo dstInfo(destPath);
    return srcInfo.lastModified() > dstInfo.lastModified() || srcInfo.size() != dstInfo.size();
}

void printProgress(QTextStream &out, const PipelineOptions &opts, int current, int total, const QString &stage, const QString &label)
{
    if (!opts.showProgress) {
        return;
    }
    out << '[' << current << '/' << total << "] " << stage << ": " << label << '\n';
    out.flush();
}

QString findShaderCompiler()
{
    QString glslc = QStandardPaths::findExecutable(QStringLiteral("glslc"));
    if (!glslc.isEmpty()) {
        return glslc;
    }
    return QStandardPaths::findExecutable(QStringLiteral("glslangValidator"));
}

int compileShaders(const PipelineOptions &opts, QJsonArray &manifestEntries, QTextStream &out, QTextStream &err)
{
    static const QSet<QString> shaderExts = {
        QStringLiteral("vert"),
        QStringLiteral("frag"),
        QStringLiteral("comp"),
        QStringLiteral("glsl"),
    };

    const QList<AssetEntry> shaders = findAssets(opts.projectDir, shaderExts);
    if (shaders.isEmpty()) {
        out << i18n("No shader files found.") << '\n';
        return 0;
    }

    const QString compiler = findShaderCompiler();
    if (compiler.isEmpty()) {
        err << i18n("Warning: neither glslc nor glslangValidator was found on PATH; skipping shader compilation.") << '\n';
        return 0;
    }

    const bool isGlslc = QFileInfo(compiler).baseName() == QStringLiteral("glslc");
    const int total = static_cast<int>(shaders.size());

    for (int i = 0; i < total; ++i) {
        const AssetEntry &entry = shaders.at(i);
        printProgress(out, opts, i + 1, total, QStringLiteral("shaders"), entry.relativePath);

        QString relativeOutput = entry.relativePath;
        if (relativeOutput.startsWith(QStringLiteral("shaders/"))) {
            relativeOutput = relativeOutput.mid(QStringLiteral("shaders/").size());
        }
        const QFileInfo relInfo(relativeOutput);
        const QString relDir = relInfo.path();
        const QString baseName = relInfo.completeBaseName() + QStringLiteral(".spv");
        const QString outputRel = (relDir.isEmpty() || relDir == QStringLiteral(".")) ? QStringLiteral("shaders/") + baseName
                                                                                      : QStringLiteral("shaders/") + relDir + QLatin1Char('/') + baseName;
        const QString destPath = QDir(opts.outputDir).filePath(outputRel);
        QDir().mkpath(QFileInfo(destPath).absolutePath());

        if (needsRebuild(entry.absolutePath, destPath, opts.force)) {
            QStringList args;
            if (isGlslc) {
                args << entry.absolutePath << QStringLiteral("-o") << destPath;
            } else {
                args << QStringLiteral("-V") << entry.absolutePath << QStringLiteral("-o") << destPath;
            }

            QProcess proc;
            proc.start(compiler, args);
            if (!proc.waitForFinished(-1) || proc.exitCode() != 0) {
                err << i18n("Failed to compile shader %1: %2", entry.relativePath, QString::fromLocal8Bit(proc.readAllStandardError())) << '\n';
                return 3;
            }
        }

        QJsonObject obj;
        obj.insert(QStringLiteral("type"), QStringLiteral("shader"));
        obj.insert(QStringLiteral("source"), entry.relativePath);
        obj.insert(QStringLiteral("output"), outputRel);
        manifestEntries.append(obj);
    }

    return 0;
}

int copyAssetStage(const PipelineOptions &opts,
                   const QString &stageName,
                   const QSet<QString> &extensions,
                   QJsonArray &manifestEntries,
                   QTextStream &out,
                   QTextStream &err)
{
    const QList<AssetEntry> assets = findAssets(opts.projectDir, extensions);
    if (assets.isEmpty()) {
        out << i18n("No %1 files found.", stageName) << '\n';
        return 0;
    }

    const int total = static_cast<int>(assets.size());
    for (int i = 0; i < total; ++i) {
        const AssetEntry &entry = assets.at(i);
        printProgress(out, opts, i + 1, total, stageName, entry.relativePath);

        const QString relativeOut = stageName + QLatin1Char('/') + entry.relativePath;
        const QString destPath = QDir(opts.outputDir).filePath(relativeOut);
        QDir().mkpath(QFileInfo(destPath).absolutePath());

        if (needsRebuild(entry.absolutePath, destPath, opts.force)) {
            if (QFile::exists(destPath) && !QFile::remove(destPath)) {
                err << i18n("Failed to replace output file: %1", destPath) << '\n';
                return 3;
            }
            if (!QFile::copy(entry.absolutePath, destPath)) {
                err << i18n("Failed to copy asset %1 to %2", entry.relativePath, destPath) << '\n';
                return 3;
            }
        }

        QJsonObject obj;
        obj.insert(QStringLiteral("type"), stageName);
        obj.insert(QStringLiteral("source"), entry.relativePath);
        obj.insert(QStringLiteral("output"), relativeOut);
        manifestEntries.append(obj);
    }

    return 0;
}

bool writeManifest(const QString &outputDir, const QJsonArray &entries, QTextStream &err)
{
    QDir().mkpath(outputDir);
    const QString manifestPath = QDir(outputDir).filePath(QStringLiteral("manifest.json"));

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("generatedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    root.insert(QStringLiteral("assets"), entries);

    QFile file(manifestPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        err << i18n("Failed to write manifest: %1", manifestPath) << '\n';
        return false;
    }

    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("kaira_asset_pipeline"));
    QCoreApplication::setApplicationVersion(QStringLiteral(KAIRA_VERSION));
    KLocalizedString::setApplicationDomain("kaira");

    QCommandLineParser parser;
    parser.setApplicationDescription(i18n("Compile shaders and pack texture/audio assets for a Kaira project."));
    parser.addHelpOption();
    parser.addVersionOption();

    parser.addPositionalArgument(QStringLiteral("stage"), i18n("Stage to run: compile-shaders, pack-textures, pack-audio, or all."));

    const QCommandLineOption projectOption({QStringLiteral("p"), QStringLiteral("project")}, i18n("Path to the project directory."), i18n("dir"));
    const QCommandLineOption outputOption({QStringLiteral("o"), QStringLiteral("output")},
                                          i18n("Output directory for processed assets (defaults to <project>/build/assets)."),
                                          i18n("dir"));
    const QCommandLineOption forceOption(QStringLiteral("force"), i18n("Rebuild all assets even if up to date."));
    const QCommandLineOption progressOption(QStringLiteral("progress"), i18n("Print machine-readable [current/total] progress lines."));

    parser.addOption(projectOption);
    parser.addOption(outputOption);
    parser.addOption(forceOption);
    parser.addOption(progressOption);
    parser.process(app);

    QTextStream out(stdout);
    QTextStream err(stderr);

    const QStringList positional = parser.positionalArguments();
    const QString stage = positional.isEmpty() ? QStringLiteral("all") : positional.first();

    PipelineOptions opts;
    opts.projectDir = parser.value(projectOption);
    opts.outputDir = parser.value(outputOption);
    opts.force = parser.isSet(forceOption);
    opts.showProgress = parser.isSet(progressOption);

    if (opts.projectDir.isEmpty()) {
        err << i18n("--project is required.") << '\n';
        return 1;
    }
    if (opts.outputDir.isEmpty()) {
        opts.outputDir = QDir(opts.projectDir).filePath(QStringLiteral("build/assets"));
    }

    QJsonArray manifestEntries;

    if (stage == QStringLiteral("compile-shaders") || stage == QStringLiteral("all")) {
        const int rc = compileShaders(opts, manifestEntries, out, err);
        if (rc != 0) {
            return rc;
        }
    }

    if (stage == QStringLiteral("pack-textures") || stage == QStringLiteral("all")) {
        static const QSet<QString> textureExts = {
            QStringLiteral("png"),
            QStringLiteral("jpg"),
            QStringLiteral("jpeg"),
            QStringLiteral("webp"),
            QStringLiteral("bmp"),
            QStringLiteral("tga"),
        };
        const int rc = copyAssetStage(opts, QStringLiteral("textures"), textureExts, manifestEntries, out, err);
        if (rc != 0) {
            return rc;
        }
    }

    if (stage == QStringLiteral("pack-audio") || stage == QStringLiteral("all")) {
        static const QSet<QString> audioExts = {
            QStringLiteral("wav"),
            QStringLiteral("ogg"),
            QStringLiteral("flac"),
            QStringLiteral("mp3"),
            QStringLiteral("opus"),
        };
        const int rc = copyAssetStage(opts, QStringLiteral("audio"), audioExts, manifestEntries, out, err);
        if (rc != 0) {
            return rc;
        }
    }

    if (stage != QStringLiteral("compile-shaders") && stage != QStringLiteral("pack-textures") && stage != QStringLiteral("pack-audio")
        && stage != QStringLiteral("all")) {
        err << i18n("Unknown stage: %1. Use compile-shaders, pack-textures, pack-audio, or all.", stage) << '\n';
        return 2;
    }

    if (!writeManifest(opts.outputDir, manifestEntries, err)) {
        return 4;
    }

    out << i18n("Asset pipeline finished (%1 assets) -> %2", manifestEntries.size(), opts.outputDir) << '\n';
    return 0;
}
