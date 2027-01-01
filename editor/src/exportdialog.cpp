// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "exportdialog.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KMessageBox>
#include <KSharedConfig>
#include <KUrlRequester>

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QUrl>
#include <QVBoxLayout>

namespace
{

enum ExecutableSource {
    RuntimeRunnerSource = 0,
    CppExecutableSource = 1,
};

QString defaultBaseName(const kaira::shared::Project &project)
{
    return exporter::sanitizeExecutableName(QString::fromStdString(project.name.empty() ? "game" : project.name));
}

bool isArchivePath(const QString &path)
{
    const QString lower = path.toLower();
    return lower.endsWith(QStringLiteral(".zip")) || lower.endsWith(QStringLiteral(".tar.gz")) || lower.endsWith(QStringLiteral(".tgz"));
}

} // namespace

ExportDialog::ExportDialog(const QString &projectDir,
                           const kaira::shared::Project &project,
                           const QString &defaultRunnerPath,
                           const QString &cppExecutablePath,
                           QWidget *parent)
    : QDialog(parent)
    , m_projectDir(projectDir)
    , m_project(project)
    , m_defaultRunnerPath(defaultRunnerPath)
    , m_cppExecutablePath(cppExecutablePath)
{
    setWindowTitle(i18n("Export Game"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("document-export")));
    resize(560, 520);

    setupUi();
    loadSettings();
    updateModeUi();
    updateRunnerWarning();
    updateRunAfterExportState();
}

ExportDialogResult ExportDialog::result() const
{
    return m_result;
}

void ExportDialog::setupUi()
{
    auto *rootLayout = new QVBoxLayout(this);

    auto *modeGroup = new QGroupBox(i18n("Export Mode"), this);
    auto *modeLayout = new QVBoxLayout(modeGroup);
    m_standaloneRadio = new QRadioButton(i18n("Standalone game folder (executable + game.zip)"), modeGroup);
    m_archiveRadio = new QRadioButton(i18n("Asset pack only (.zip or .tar.gz)"), modeGroup);
    m_standaloneRadio->setChecked(true);
    modeLayout->addWidget(m_standaloneRadio);
    modeLayout->addWidget(m_archiveRadio);
    rootLayout->addWidget(modeGroup);

    auto *outputGroup = new QGroupBox(i18n("Output"), this);
    auto *outputForm = new QFormLayout(outputGroup);
    m_outputRequester = new KUrlRequester(outputGroup);
    outputForm->addRow(i18n("Destination:"), m_outputRequester);
    rootLayout->addWidget(outputGroup);

    m_executableGroup = new QGroupBox(i18n("Executable"), this);
    auto *execForm = new QFormLayout(m_executableGroup);
    if (isCppProject()) {
        m_executableSourceCombo = new QComboBox(m_executableGroup);
        m_executableSourceCombo->addItem(i18n("Kaira runtime runner (kaira_runtime_runner)"), RuntimeRunnerSource);
        m_executableSourceCombo->addItem(i18n("Project C++ executable"), CppExecutableSource);
        m_executableSourceCombo->setCurrentIndex(m_executableSourceCombo->findData(CppExecutableSource));
        execForm->addRow(i18n("Binary source:"), m_executableSourceCombo);
    }

    m_runnerRequester = new KUrlRequester(m_executableGroup);
    m_runnerRequester->setMode(KFile::File | KFile::ExistingOnly | KFile::LocalOnly);
    m_runnerRequester->setPlaceholderText(m_defaultRunnerPath.isEmpty() ? i18n("Select runtime executable") : m_defaultRunnerPath);
    execForm->addRow(i18n("Executable path:"), m_runnerRequester);

    m_runnerWarningLabel = new QLabel(m_executableGroup);
    m_runnerWarningLabel->setWordWrap(true);
    QPalette warnPalette = m_runnerWarningLabel->palette();
    warnPalette.setColor(QPalette::WindowText, warnPalette.color(QPalette::Active, QPalette::LinkVisited));
    m_runnerWarningLabel->setPalette(warnPalette);
    execForm->addRow(QString(), m_runnerWarningLabel);
    rootLayout->addWidget(m_executableGroup);

    auto *optionsGroup = new QGroupBox(i18n("Options"), this);
    auto *optionsLayout = new QVBoxLayout(optionsGroup);
    m_cookCheck = new QCheckBox(i18n("Cook project manifest and scenes to binary format (--cook)"), optionsGroup);
    m_cookCheck->setChecked(true);
    m_validateCheck = new QCheckBox(i18n("Validate project.kaira and entry scene before exporting (--validate)"), optionsGroup);
    m_validateCheck->setChecked(true);
    m_runAfterExportCheck = new QCheckBox(i18n("Run after export"), optionsGroup);
    optionsLayout->addWidget(m_cookCheck);
    optionsLayout->addWidget(m_validateCheck);
    optionsLayout->addWidget(m_runAfterExportCheck);
    rootLayout->addWidget(optionsGroup);

    auto *excludesGroup = new QGroupBox(i18n("Exclude Patterns"), this);
    auto *excludesLayout = new QVBoxLayout(excludesGroup);
    auto *builtInHint = new QLabel(i18n("Always excluded: .git, build, .cache, export"), excludesGroup);
    builtInHint->setEnabled(false);
    excludesLayout->addWidget(builtInHint);

    m_excludeList = new QListWidget(excludesGroup);
    m_excludeList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    excludesLayout->addWidget(m_excludeList);

    auto *excludeRow = new QHBoxLayout();
    m_excludeInput = new QLineEdit(excludesGroup);
    m_excludeInput->setPlaceholderText(i18n("Substring pattern to exclude (e.g. .kra, tmp/)"));
    m_addExcludeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add"), excludesGroup);
    m_removeExcludeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("Remove"), excludesGroup);
    excludeRow->addWidget(m_excludeInput, 1);
    excludeRow->addWidget(m_addExcludeButton);
    excludeRow->addWidget(m_removeExcludeButton);
    excludesLayout->addLayout(excludeRow);
    rootLayout->addWidget(excludesGroup, 1);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton *exportButton = buttonBox->button(QDialogButtonBox::Ok);
    exportButton->setText(i18n("Export"));
    exportButton->setIcon(QIcon::fromTheme(QStringLiteral("document-export")));
    connect(buttonBox, &QDialogButtonBox::accepted, this, &ExportDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &ExportDialog::reject);
    rootLayout->addWidget(buttonBox);

    connect(m_standaloneRadio, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            m_lastArchivePath = m_outputRequester->text().trimmed();
        } else {
            m_lastStandaloneDir = m_outputRequester->text().trimmed();
        }
        updateModeUi();
        updateRunAfterExportState();
        updateRunnerWarning();
    });

    connect(m_outputRequester, &KUrlRequester::textChanged, this, &ExportDialog::updateRunAfterExportState);
    connect(m_runnerRequester, &KUrlRequester::textChanged, this, &ExportDialog::updateRunnerWarning);

    if (m_executableSourceCombo != nullptr) {
        connect(m_executableSourceCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
            const int source = m_executableSourceCombo->currentData().toInt();
            if (source == CppExecutableSource) {
                m_runnerRequester->setText(m_cppExecutablePath);
                m_runnerRequester->setPlaceholderText(i18n("Build the C++ project or select its executable"));
            } else {
                m_runnerRequester->setText(m_defaultRunnerPath);
                m_runnerRequester->setPlaceholderText(i18n("Auto-detect kaira_runtime_runner"));
            }
            updateRunnerWarning();
        });
    }

    auto addPattern = [this]() {
        const QString pattern = m_excludeInput->text().trimmed();
        if (pattern.isEmpty()) {
            return;
        }
        if (m_excludeList->findItems(pattern, Qt::MatchExactly).isEmpty()) {
            m_excludeList->addItem(pattern);
        }
        m_excludeInput->clear();
    };
    connect(m_addExcludeButton, &QPushButton::clicked, this, addPattern);
    connect(m_excludeInput, &QLineEdit::returnPressed, this, addPattern);
    connect(m_removeExcludeButton, &QPushButton::clicked, this, [this]() {
        const QList<QListWidgetItem *> selected = m_excludeList->selectedItems();
        for (QListWidgetItem *item : selected) {
            delete item;
        }
    });
}

void ExportDialog::loadSettings()
{
    const KConfigGroup group = KSharedConfig::openConfig()->group(QStringLiteral("ExportSettings")).group(configGroupName());

    const QString base = defaultBaseName(m_project);
    m_lastStandaloneDir = group.readEntry(QStringLiteral("StandaloneOutputDir"), QDir(m_projectDir).filePath(QStringLiteral("export/") + base));
    m_lastArchivePath = group.readEntry(QStringLiteral("ArchiveOutputPath"), QDir(m_projectDir).filePath(base + QStringLiteral(".zip")));

    const bool standalone = group.readEntry(QStringLiteral("Mode"), QStringLiteral("standalone")) != QLatin1String("archive");
    if (standalone) {
        m_standaloneRadio->setChecked(true);
    } else {
        m_archiveRadio->setChecked(true);
    }

    m_cookCheck->setChecked(group.readEntry(QStringLiteral("CookAssets"), true));
    m_validateCheck->setChecked(group.readEntry(QStringLiteral("ValidateProject"), true));
    m_runAfterExportCheck->setChecked(group.readEntry(QStringLiteral("RunAfterExport"), false));

    const QStringList excludes = group.readEntry(QStringLiteral("ExtraExcludes"), QStringList{});
    m_excludeList->clear();
    for (const QString &pattern : excludes) {
        if (!pattern.trimmed().isEmpty()) {
            m_excludeList->addItem(pattern.trimmed());
        }
    }

    if (m_executableSourceCombo != nullptr) {
        const bool useCpp = group.readEntry(QStringLiteral("UseCppExecutable"), true);
        const int idx = m_executableSourceCombo->findData(useCpp ? CppExecutableSource : RuntimeRunnerSource);
        if (idx >= 0) {
            m_executableSourceCombo->setCurrentIndex(idx);
        }
    }

    const QString savedRunner = group.readEntry(QStringLiteral("CustomRunnerPath"), QString());
    if (!savedRunner.isEmpty()) {
        m_runnerRequester->setText(savedRunner);
    } else if (m_executableSourceCombo != nullptr && m_executableSourceCombo->currentData().toInt() == CppExecutableSource) {
        m_runnerRequester->setText(m_cppExecutablePath);
    } else {
        m_runnerRequester->setText(m_defaultRunnerPath);
    }
}

void ExportDialog::saveSettings() const
{
    KConfigGroup group = KSharedConfig::openConfig()->group(QStringLiteral("ExportSettings")).group(configGroupName());

    const bool standalone = m_standaloneRadio->isChecked();
    group.writeEntry(QStringLiteral("Mode"), standalone ? QStringLiteral("standalone") : QStringLiteral("archive"));
    if (standalone) {
        group.writeEntry(QStringLiteral("StandaloneOutputDir"), normalizedOutputPath());
        group.writeEntry(QStringLiteral("ArchiveOutputPath"), m_lastArchivePath);
    } else {
        group.writeEntry(QStringLiteral("StandaloneOutputDir"), m_lastStandaloneDir);
        group.writeEntry(QStringLiteral("ArchiveOutputPath"), normalizedOutputPath());
    }

    group.writeEntry(QStringLiteral("CookAssets"), m_cookCheck->isChecked());
    group.writeEntry(QStringLiteral("ValidateProject"), m_validateCheck->isChecked());
    group.writeEntry(QStringLiteral("RunAfterExport"), m_runAfterExportCheck->isChecked());
    group.writeEntry(QStringLiteral("ExtraExcludes"), currentExcludes());

    if (m_executableSourceCombo != nullptr) {
        group.writeEntry(QStringLiteral("UseCppExecutable"), m_executableSourceCombo->currentData().toInt() == CppExecutableSource);
    }
    group.writeEntry(QStringLiteral("CustomRunnerPath"), m_runnerRequester->text().trimmed());
    group.syncNow();
}

void ExportDialog::updateModeUi()
{
    const bool standalone = m_standaloneRadio->isChecked();
    m_executableGroup->setEnabled(standalone);

    if (standalone) {
        m_outputRequester->setMode(KFile::Directory | KFile::LocalOnly);
        m_outputRequester->setNameFilter(QString());
        m_outputRequester->setPlaceholderText(i18n("Select output folder"));
        m_outputRequester->setText(m_lastStandaloneDir);
    } else {
        m_outputRequester->setMode(KFile::File | KFile::LocalOnly);
        m_outputRequester->setNameFilter(i18n("*.zip|ZIP Archive\n*.tar.gz *.tgz|Compressed Tar Archive"));
        m_outputRequester->setPlaceholderText(i18n("Select output archive (.zip or .tar.gz)"));
        m_outputRequester->setText(m_lastArchivePath);
    }
}

void ExportDialog::updateRunAfterExportState()
{
    if (m_standaloneRadio->isChecked()) {
        m_runAfterExportCheck->setEnabled(true);
        return;
    }

    const QString path = m_outputRequester->text().trimmed().toLower();
    const bool canRun = path.isEmpty() || path.endsWith(QStringLiteral(".zip")) || !isArchivePath(path);
    m_runAfterExportCheck->setEnabled(canRun);
    if (!canRun) {
        m_runAfterExportCheck->setChecked(false);
    }
}

void ExportDialog::updateRunnerWarning()
{
    if (!m_standaloneRadio->isChecked()) {
        m_runnerWarningLabel->clear();
        m_runnerWarningLabel->hide();
        return;
    }

    const QString runner = selectedRunnerPath();
    if (runner.isEmpty()) {
        if (m_executableSourceCombo != nullptr && m_executableSourceCombo->currentData().toInt() == CppExecutableSource) {
            m_runnerWarningLabel->setText(i18n("No built C++ executable found. Build the project first or pick an executable manually."));
        } else {
            m_runnerWarningLabel->setText(i18n("Could not auto-detect kaira_runtime_runner. Select an executable manually."));
        }
        m_runnerWarningLabel->show();
        return;
    }

    const QFileInfo info(runner);
    if (!info.exists() || !info.isFile()) {
        m_runnerWarningLabel->setText(i18n("Executable does not exist: %1", runner));
        m_runnerWarningLabel->show();
        return;
    }

    m_runnerWarningLabel->clear();
    m_runnerWarningLabel->hide();
}

QString ExportDialog::configGroupName() const
{
    const QString canonical = QFileInfo(m_projectDir).absoluteFilePath();
    const QByteArray hash = QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString::fromLatin1(hash.left(16));
}

QString ExportDialog::normalizedOutputPath() const
{
    QString path = m_outputRequester->text().trimmed();
    if (path.isEmpty()) {
        return {};
    }

    if (!m_standaloneRadio->isChecked() && !isArchivePath(path)) {
        path += QStringLiteral(".zip");
    }
    return path;
}

QString ExportDialog::selectedRunnerPath() const
{
    const QString explicitPath = m_runnerRequester->text().trimmed();
    if (!explicitPath.isEmpty()) {
        return explicitPath;
    }
    if (m_executableSourceCombo != nullptr && m_executableSourceCombo->currentData().toInt() == CppExecutableSource) {
        return m_cppExecutablePath;
    }
    return m_defaultRunnerPath;
}

QStringList ExportDialog::currentExcludes() const
{
    QStringList excludes;
    for (int i = 0; i < m_excludeList->count(); ++i) {
        const QString itemText = m_excludeList->item(i)->text().trimmed();
        if (!itemText.isEmpty()) {
            excludes.append(itemText);
        }
    }
    return excludes;
}

bool ExportDialog::isCppProject() const
{
    return m_project.scriptingMode != kaira::shared::ScriptingMode::Lua;
}

void ExportDialog::accept()
{
    const QString outputPath = normalizedOutputPath();
    if (outputPath.isEmpty()) {
        KMessageBox::error(this, i18n("Choose an output destination before exporting."), i18n("Export Game"));
        return;
    }

    const bool standalone = m_standaloneRadio->isChecked();
    const QString runnerPath = selectedRunnerPath();
    if (standalone) {
        const QFileInfo runnerInfo(runnerPath);
        if (runnerPath.isEmpty() || !runnerInfo.exists() || !runnerInfo.isFile()) {
            KMessageBox::error(this, i18n("Select a valid runtime executable to bundle with the standalone export."), i18n("Export Game"));
            return;
        }
    }

    m_result.mode = standalone ? exporter::ExportMode::Standalone : exporter::ExportMode::AssetPack;
    m_result.outputPath = outputPath;
    m_result.runnerPath = standalone ? QFileInfo(runnerPath).absoluteFilePath() : QString();
    m_result.executableName = standalone ? exporter::sanitizeExecutableName(QString::fromStdString(m_project.name), m_result.runnerPath) : QString();
    m_result.extraExcludes = currentExcludes();
    m_result.cookAssets = m_cookCheck->isChecked();
    m_result.validateProject = m_validateCheck->isChecked();
    m_result.runAfterExport = m_runAfterExportCheck->isEnabled() && m_runAfterExportCheck->isChecked();

    saveSettings();
    QDialog::accept();
}
