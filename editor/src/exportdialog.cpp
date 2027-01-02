// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "exportdialog.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KPageWidgetItem>
#include <KSharedConfig>
#include <KUrlRequester>
#include <kconfig_version.h>

#include <QAction>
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
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWidget>
#include <QtGlobal>

namespace
{

enum ExecutableSource {
    RuntimeRunnerSource = 0,
    CppExecutableSource = 1,
};

QString targetConfigKey(exporter::ExportTarget target)
{
    switch (target) {
    case exporter::ExportTarget::Linux:
        return QStringLiteral("linux");
    case exporter::ExportTarget::Windows:
        return QStringLiteral("windows");
    case exporter::ExportTarget::AssetPack:
        return QStringLiteral("archive");
    }
    return QStringLiteral("linux");
}

exporter::ExportTarget targetFromConfigKey(const QString &key)
{
    if (key == QLatin1String("windows")) {
        return exporter::ExportTarget::Windows;
    }
    if (key == QLatin1String("archive")) {
        return exporter::ExportTarget::AssetPack;
    }
    if (key == QLatin1String("linux")) {
        return exporter::ExportTarget::Linux;
    }
    return exporter::nativeExportTarget();
}

QString targetDisplayName(exporter::ExportTarget target)
{
    switch (target) {
    case exporter::ExportTarget::Linux:
        return i18n("Linux (x86_64)");
    case exporter::ExportTarget::Windows:
        return i18n("Windows (x86_64)");
    case exporter::ExportTarget::AssetPack:
        return i18n("Asset Pack");
    }
    return {};
}

QString targetHeaderText(exporter::ExportTarget target)
{
    switch (target) {
    case exporter::ExportTarget::Linux:
        return i18n("Export standalone Linux bundle (executable + game.zip)");
    case exporter::ExportTarget::Windows:
        return i18n("Export standalone Windows bundle (.exe + game.zip)");
    case exporter::ExportTarget::AssetPack:
        return i18n("Export asset pack archive only (.zip or .tar.gz)");
    }
    return {};
}

QIcon targetIcon(exporter::ExportTarget target)
{
    switch (target) {
    case exporter::ExportTarget::Linux:
        return QIcon::fromTheme(QStringLiteral("os-linux"), QIcon::fromTheme(QStringLiteral("computer")));
    case exporter::ExportTarget::Windows:
        return QIcon::fromTheme(QStringLiteral("os-windows"), QIcon::fromTheme(QStringLiteral("computer")));
    case exporter::ExportTarget::AssetPack:
        return QIcon::fromTheme(QStringLiteral("package-x-generic"));
    }
    return QIcon::fromTheme(QStringLiteral("computer"));
}

QString defaultBaseName(const kaira::shared::Project &project)
{
    return exporter::sanitizeExecutableName(QString::fromStdString(project.name.empty() ? "game" : project.name));
}

QString defaultOutputPathForTarget(const QString &projectDir, const kaira::shared::Project &project, exporter::ExportTarget target)
{
    const QString base = defaultBaseName(project);
    const QDir dir(projectDir);
    switch (target) {
    case exporter::ExportTarget::Linux:
        return dir.filePath(QStringLiteral("export/linux/") + base);
    case exporter::ExportTarget::Windows:
        return dir.filePath(QStringLiteral("export/win64/") + base);
    case exporter::ExportTarget::AssetPack:
        return dir.filePath(base + QStringLiteral(".zip"));
    }
    return dir.filePath(QStringLiteral("export/") + base);
}

bool isArchivePath(const QString &path)
{
    const QString lower = path.toLower();
    return lower.endsWith(QStringLiteral(".zip")) || lower.endsWith(QStringLiteral(".tar.gz")) || lower.endsWith(QStringLiteral(".tgz"));
}

QString windowsTemplateInstallDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir(base).filePath(QStringLiteral("kaira/templates/win64"));
}

} // namespace

ExportDialog::ExportDialog(const QString &projectDir,
                           const kaira::shared::Project &project,
                           const QString &defaultRunnerPath,
                           const QString &cppExecutablePath,
                           QWidget *parent)
    : KPageDialog(parent)
    , m_projectDir(projectDir)
    , m_project(project)
    , m_defaultRunnerPath(defaultRunnerPath)
    , m_cppExecutablePath(cppExecutablePath)
{
    setWindowTitle(i18n("Export Game"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("document-export")));
    setFaceType(KPageDialog::List);
    setStandardButtons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    QPushButton *exportButton = button(QDialogButtonBox::Ok);
    if (exportButton != nullptr) {
        exportButton->setText(i18n("Export"));
        exportButton->setIcon(QIcon::fromTheme(QStringLiteral("document-export")));
        exportButton->setDefault(true);
    }

    resize(720, 560);

    m_downloader = new ExportTemplateDownloader(this);
    connect(m_downloader, &ExportTemplateDownloader::progressChanged, this, [this](int percent) {
        if (m_downloadingPageIndex < 0 || m_downloadingPageIndex >= m_pages.size()) {
            return;
        }
        TargetPage &page = m_pages[m_downloadingPageIndex];
        if (page.downloadProgressBar != nullptr) {
            if (percent > 0) {
                page.downloadProgressBar->setRange(0, 100);
                page.downloadProgressBar->setValue(percent);
            } else {
                page.downloadProgressBar->setRange(0, 0);
            }
        }
    });
    connect(m_downloader, &ExportTemplateDownloader::downloadFinished, this, [this](const QString &installedPath) {
        const int idx = m_downloadingPageIndex;
        m_downloadingPageIndex = -1;
        setAllDownloadActionsEnabled(true);
        if (idx < 0 || idx >= m_pages.size()) {
            return;
        }
        TargetPage &page = m_pages[idx];
        setDownloadUiActive(page, false);
        if (page.runnerRequester != nullptr) {
            page.runnerRequester->setText(installedPath);
        }
        if (page.runnerWarningWidget != nullptr) {
            page.runnerWarningWidget->removeAction(page.downloadRunnerAction);
            page.runnerWarningWidget->setMessageType(KMessageWidget::Positive);
            page.runnerWarningWidget->setText(i18n("Installed runner to %1.", installedPath));
            page.runnerWarningWidget->animatedShow();
        }
    });
    connect(m_downloader, &ExportTemplateDownloader::downloadFailed, this, [this](const QString &errorMessage) {
        const int idx = m_downloadingPageIndex;
        m_downloadingPageIndex = -1;
        setAllDownloadActionsEnabled(true);
        if (idx < 0 || idx >= m_pages.size()) {
            return;
        }
        TargetPage &page = m_pages[idx];
        setDownloadUiActive(page, false);
        if (page.runnerWarningWidget != nullptr) {
            page.runnerWarningWidget->setMessageType(KMessageWidget::Error);
            page.runnerWarningWidget->setText(errorMessage);
            page.runnerWarningWidget->animatedShow();
        }
    });

    setupUi();
    loadSettings();
}

ExportDialogResult ExportDialog::result() const
{
    return m_result;
}

void ExportDialog::setupUi()
{
    m_pages.clear();
    m_pages.append(createTargetPage(exporter::ExportTarget::Linux));
    m_pages.append(createTargetPage(exporter::ExportTarget::Windows));
    m_pages.append(createTargetPage(exporter::ExportTarget::AssetPack));
}

ExportDialog::TargetPage ExportDialog::createTargetPage(exporter::ExportTarget target)
{
    TargetPage page;
    page.target = target;

    const bool isStandalone = (target != exporter::ExportTarget::AssetPack);
    const bool supportsCppSource = isStandalone && isCppProject() && (target == exporter::nativeExportTarget());

    auto *container = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(container);

    auto *outputGroup = new QGroupBox(i18n("Output"), container);
    auto *outputForm = new QFormLayout(outputGroup);
    page.outputRequester = new KUrlRequester(outputGroup);
    if (isStandalone) {
        page.outputRequester->setMode(KFile::Directory | KFile::LocalOnly);
        page.outputRequester->setPlaceholderText(i18n("Select output folder"));
    } else {
        page.outputRequester->setMode(KFile::File | KFile::LocalOnly);
        page.outputRequester->setNameFilter(i18n("*.zip|ZIP Archive\n*.tar.gz *.tgz|Compressed Tar Archive"));
        page.outputRequester->setPlaceholderText(i18n("Select output archive (.zip or .tar.gz)"));
    }
    outputForm->addRow(i18n("&Destination:"), page.outputRequester);
    rootLayout->addWidget(outputGroup);

    if (isStandalone) {
        auto *execGroup = new QGroupBox(i18n("Executable"), container);
        auto *execLayout = new QVBoxLayout(execGroup);
        auto *execForm = new QFormLayout();

        if (supportsCppSource) {
            page.executableSourceCombo = new QComboBox(execGroup);
            page.executableSourceCombo->addItem(i18n("Kaira runtime runner (kaira_runtime_runner)"), RuntimeRunnerSource);
            page.executableSourceCombo->addItem(i18n("Project C++ executable"), CppExecutableSource);
            page.executableSourceCombo->setCurrentIndex(page.executableSourceCombo->findData(CppExecutableSource));
            execForm->addRow(i18n("&Binary source:"), page.executableSourceCombo);
        }

        page.runnerRequester = new KUrlRequester(execGroup);
        page.runnerRequester->setMode(KFile::File | KFile::ExistingOnly | KFile::LocalOnly);
        const QString defaultRunner = defaultRunnerForTarget(target);
        if (target == exporter::ExportTarget::Windows) {
            page.runnerRequester->setNameFilter(i18n("*.exe|Windows Executable\n*|All Files"));
            page.runnerRequester->setPlaceholderText(defaultRunner.isEmpty() ? i18n("Select kaira_runtime_runner.exe") : defaultRunner);
        } else {
            page.runnerRequester->setPlaceholderText(defaultRunner.isEmpty() ? i18n("Select runtime executable") : defaultRunner);
        }
        execForm->addRow(i18n("&Executable path:"), page.runnerRequester);
        execLayout->addLayout(execForm);

        page.runnerWarningWidget = new KMessageWidget(execGroup);
        page.runnerWarningWidget->setMessageType(KMessageWidget::Warning);
        page.runnerWarningWidget->setCloseButtonVisible(false);
        page.runnerWarningWidget->setWordWrap(true);
        page.runnerWarningWidget->hide();

        page.downloadRunnerAction = new QAction(QIcon::fromTheme(QStringLiteral("download")), i18n("Download from GitHub"), execGroup);
        page.runnerWarningWidget->addAction(page.downloadRunnerAction);
        execLayout->addWidget(page.runnerWarningWidget);

        page.downloadProgressRow = new QWidget(execGroup);
        auto *progressLayout = new QHBoxLayout(page.downloadProgressRow);
        progressLayout->setContentsMargins(0, 0, 0, 0);
        page.downloadProgressBar = new QProgressBar(page.downloadProgressRow);
        page.downloadProgressBar->setRange(0, 0);
        page.downloadProgressBar->setTextVisible(true);
        page.cancelDownloadButton = new QPushButton(QIcon::fromTheme(QStringLiteral("dialog-cancel")), i18n("Cancel"), page.downloadProgressRow);
        progressLayout->addWidget(page.downloadProgressBar, 1);
        progressLayout->addWidget(page.cancelDownloadButton);
        page.downloadProgressRow->hide();
        execLayout->addWidget(page.downloadProgressRow);

        rootLayout->addWidget(execGroup);

        if (target == exporter::ExportTarget::Windows) {
            auto *iconGroup = new QGroupBox(i18n("Executable Icon"), container);
            auto *iconLayout = new QVBoxLayout(iconGroup);
            page.embedIconCheck = new QCheckBox(i18n("Embed icon into Windows executable"), iconGroup);
            page.embedIconCheck->setChecked(true);
            iconLayout->addWidget(page.embedIconCheck);

            auto *iconForm = new QFormLayout();
            page.iconRequester = new KUrlRequester(iconGroup);
            page.iconRequester->setMode(KFile::File | KFile::ExistingOnly | KFile::LocalOnly);
            page.iconRequester->setNameFilter(i18n("*.png *.ico *.bmp *.jpg *.jpeg *.tga|Icon Images\n*|All Files"));
            const QString projectIcon = QString::fromStdString(m_project.icon);
            page.iconRequester->setPlaceholderText(projectIcon.isEmpty() ? i18n("Default Kaira logo") : i18n("Project icon (%1)", projectIcon));
            iconForm->addRow(i18n("&Custom icon:"), page.iconRequester);
            iconLayout->addLayout(iconForm);

            connect(page.embedIconCheck, &QCheckBox::toggled, page.iconRequester, &QWidget::setEnabled);
            rootLayout->addWidget(iconGroup);
        }
    }

    auto *optionsGroup = new QGroupBox(i18n("Options"), container);
    auto *optionsLayout = new QVBoxLayout(optionsGroup);
    page.cookCheck = new QCheckBox(i18n("Cook project manifest and scenes to binary format (--cook)"), optionsGroup);
    page.cookCheck->setChecked(true);
    page.validateCheck = new QCheckBox(i18n("Validate project.kaira and entry scene before exporting (--validate)"), optionsGroup);
    page.validateCheck->setChecked(true);
    page.runAfterExportCheck = new QCheckBox(i18n("Run after export"), optionsGroup);
    optionsLayout->addWidget(page.cookCheck);
    optionsLayout->addWidget(page.validateCheck);
    optionsLayout->addWidget(page.runAfterExportCheck);
    rootLayout->addWidget(optionsGroup);

    auto *excludesGroup = new QGroupBox(i18n("Exclude Patterns"), container);
    auto *excludesLayout = new QVBoxLayout(excludesGroup);
    auto *builtInHint = new QLabel(i18n("Always excluded: .git, build, .cache, export"), excludesGroup);
    builtInHint->setEnabled(false);
    excludesLayout->addWidget(builtInHint);

    page.excludeList = new QListWidget(excludesGroup);
    page.excludeList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    excludesLayout->addWidget(page.excludeList);

    auto *excludeRow = new QHBoxLayout();
    page.excludeInput = new QLineEdit(excludesGroup);
    page.excludeInput->setPlaceholderText(i18n("Substring pattern to exclude (e.g. .kra, tmp/)"));
    page.addExcludeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add"), excludesGroup);
    page.removeExcludeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("Remove"), excludesGroup);
    excludeRow->addWidget(page.excludeInput, 1);
    excludeRow->addWidget(page.addExcludeButton);
    excludeRow->addWidget(page.removeExcludeButton);
    excludesLayout->addLayout(excludeRow);
    rootLayout->addWidget(excludesGroup, 1);

    auto *item = new KPageWidgetItem(container, targetDisplayName(target));
    item->setHeader(targetHeaderText(target));
    item->setIcon(targetIcon(target));
    addPage(item);
    page.pageItem = item;

    const int pageIndex = static_cast<int>(m_pages.size());

    connect(page.outputRequester, &KUrlRequester::textChanged, this, [this, pageIndex]() {
        updateRunAfterExportState(m_pages[pageIndex]);
    });

    if (page.runnerRequester != nullptr) {
        connect(page.runnerRequester, &KUrlRequester::textChanged, this, [this, pageIndex]() {
            updateRunnerWarning(m_pages[pageIndex]);
        });
    }

    if (page.downloadRunnerAction != nullptr) {
        connect(page.downloadRunnerAction, &QAction::triggered, this, [this, pageIndex]() {
            startRunnerDownload(pageIndex);
        });
    }

    if (page.cancelDownloadButton != nullptr) {
        connect(page.cancelDownloadButton, &QPushButton::clicked, this, [this, pageIndex]() {
            if (m_downloader != nullptr) {
                m_downloader->cancel();
            }
            m_downloadingPageIndex = -1;
            setDownloadUiActive(m_pages[pageIndex], false);
            setAllDownloadActionsEnabled(true);
            updateRunnerWarning(m_pages[pageIndex]);
        });
    }

    if (page.executableSourceCombo != nullptr) {
        connect(page.executableSourceCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, pageIndex]() {
            TargetPage &p = m_pages[pageIndex];
            const int source = p.executableSourceCombo->currentData().toInt();
            if (source == CppExecutableSource) {
                p.runnerRequester->setText(m_cppExecutablePath);
                p.runnerRequester->setPlaceholderText(i18n("Build the C++ project or select its executable"));
            } else {
                const QString defaultRunner = defaultRunnerForTarget(p.target);
                p.runnerRequester->setText(defaultRunner);
                p.runnerRequester->setPlaceholderText(i18n("Auto-detect %1", exporter::runnerExecutableNameForTarget(p.target)));
            }
            updateRunnerWarning(p);
        });
    }

    auto addPattern = [this, pageIndex]() {
        TargetPage &p = m_pages[pageIndex];
        const QString pattern = p.excludeInput->text().trimmed();
        if (pattern.isEmpty()) {
            return;
        }
        if (p.excludeList->findItems(pattern, Qt::MatchExactly).isEmpty()) {
            p.excludeList->addItem(pattern);
        }
        p.excludeInput->clear();
    };
    connect(page.addExcludeButton, &QPushButton::clicked, this, addPattern);
    connect(page.excludeInput, &QLineEdit::returnPressed, this, addPattern);
    connect(page.removeExcludeButton, &QPushButton::clicked, this, [this, pageIndex]() {
        TargetPage &p = m_pages[pageIndex];
        const QList<QListWidgetItem *> selected = p.excludeList->selectedItems();
        for (QListWidgetItem *selectedItem : selected) {
            delete selectedItem;
        }
    });

    return page;
}

void ExportDialog::loadSettings()
{
    const KConfigGroup projectGroup = KSharedConfig::openConfig()->group(QStringLiteral("ExportSettings")).group(configGroupName());

    for (TargetPage &page : m_pages) {
        const KConfigGroup group = projectGroup.group(targetConfigKey(page.target));
        const QString defaultOutput = defaultOutputPathForTarget(m_projectDir, m_project, page.target);
        page.outputRequester->setText(group.readEntry(QStringLiteral("OutputPath"), defaultOutput));

        page.cookCheck->setChecked(group.readEntry(QStringLiteral("CookAssets"), true));
        page.validateCheck->setChecked(group.readEntry(QStringLiteral("ValidateProject"), true));
        page.runAfterExportCheck->setChecked(group.readEntry(QStringLiteral("RunAfterExport"), false));

        const QStringList excludes = group.readEntry(QStringLiteral("ExtraExcludes"), QStringList{});
        page.excludeList->clear();
        for (const QString &pattern : excludes) {
            if (!pattern.trimmed().isEmpty()) {
                page.excludeList->addItem(pattern.trimmed());
            }
        }

        if (page.executableSourceCombo != nullptr) {
            const bool useCpp = group.readEntry(QStringLiteral("UseCppExecutable"), true);
            const int idx = page.executableSourceCombo->findData(useCpp ? CppExecutableSource : RuntimeRunnerSource);
            if (idx >= 0) {
                page.executableSourceCombo->setCurrentIndex(idx);
            }
        }

        if (page.runnerRequester != nullptr) {
            const QString savedRunner = group.readEntry(QStringLiteral("CustomRunnerPath"), QString());
            if (!savedRunner.isEmpty()) {
                page.runnerRequester->setText(savedRunner);
            } else if (page.executableSourceCombo != nullptr && page.executableSourceCombo->currentData().toInt() == CppExecutableSource) {
                page.runnerRequester->setText(m_cppExecutablePath);
            } else {
                page.runnerRequester->setText(defaultRunnerForTarget(page.target));
            }
        }

        if (page.embedIconCheck != nullptr) {
            const bool embed = group.readEntry(QStringLiteral("EmbedIcon"), true);
            page.embedIconCheck->setChecked(embed);
            if (page.iconRequester != nullptr) {
                page.iconRequester->setText(group.readEntry(QStringLiteral("CustomIconPath"), QString()));
                page.iconRequester->setEnabled(embed);
            }
        }

        updateRunAfterExportState(page);
        updateRunnerWarning(page);
    }

    const QString lastTargetKey = projectGroup.readEntry(QStringLiteral("LastTarget"), targetConfigKey(exporter::nativeExportTarget()));
    const exporter::ExportTarget lastTarget = targetFromConfigKey(lastTargetKey);
    for (const TargetPage &page : m_pages) {
        if (page.target == lastTarget && page.pageItem != nullptr) {
            setCurrentPage(page.pageItem);
            break;
        }
    }
}

void ExportDialog::saveSettings() const
{
    KConfigGroup projectGroup = KSharedConfig::openConfig()->group(QStringLiteral("ExportSettings")).group(configGroupName());

    const TargetPage *activePage = currentTargetPage();
    if (activePage != nullptr) {
        projectGroup.writeEntry(QStringLiteral("LastTarget"), targetConfigKey(activePage->target));
    }

    for (const TargetPage &page : m_pages) {
        KConfigGroup group = projectGroup.group(targetConfigKey(page.target));
        group.writeEntry(QStringLiteral("OutputPath"), normalizedOutputPath(page));
        group.writeEntry(QStringLiteral("CookAssets"), page.cookCheck->isChecked());
        group.writeEntry(QStringLiteral("ValidateProject"), page.validateCheck->isChecked());
        group.writeEntry(QStringLiteral("RunAfterExport"), page.runAfterExportCheck->isEnabled() && page.runAfterExportCheck->isChecked());
        group.writeEntry(QStringLiteral("ExtraExcludes"), currentExcludes(page));

        if (page.executableSourceCombo != nullptr) {
            group.writeEntry(QStringLiteral("UseCppExecutable"), page.executableSourceCombo->currentData().toInt() == CppExecutableSource);
        }
        if (page.runnerRequester != nullptr) {
            group.writeEntry(QStringLiteral("CustomRunnerPath"), page.runnerRequester->text().trimmed());
        }
        if (page.embedIconCheck != nullptr) {
            group.writeEntry(QStringLiteral("EmbedIcon"), page.embedIconCheck->isChecked());
        }
        if (page.iconRequester != nullptr) {
            group.writeEntry(QStringLiteral("CustomIconPath"), page.iconRequester->text().trimmed());
        }
    }

#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
    projectGroup.syncNow();
#else
    // KConfigGroup::syncNow() was added in KF6 6.33; keep older distros building
    projectGroup.sync();
#endif
}

void ExportDialog::updateRunAfterExportState(TargetPage &page)
{
    if (page.target == exporter::ExportTarget::AssetPack) {
        const QString path = page.outputRequester->text().trimmed().toLower();
        const bool canRun = path.isEmpty() || path.endsWith(QStringLiteral(".zip")) || !isArchivePath(path);
        page.runAfterExportCheck->setEnabled(canRun);
        page.runAfterExportCheck->setToolTip(canRun ? QString() : i18n("Running directly is only supported for .zip packs."));
        if (!canRun) {
            page.runAfterExportCheck->setChecked(false);
        }
        return;
    }

    const bool isNative = (page.target == exporter::nativeExportTarget());
    page.runAfterExportCheck->setEnabled(isNative);
    page.runAfterExportCheck->setToolTip(isNative ? QString() : i18n("Cross-platform builds cannot be launched directly on this host."));
    if (!isNative) {
        page.runAfterExportCheck->setChecked(false);
    }
}

void ExportDialog::startRunnerDownload(int pageIndex)
{
    if (m_downloader == nullptr || m_downloader->isDownloading() || pageIndex < 0 || pageIndex >= m_pages.size()) {
        return;
    }

    TargetPage &page = m_pages[pageIndex];
    m_downloadingPageIndex = pageIndex;
    setAllDownloadActionsEnabled(false);
    setDownloadUiActive(page, true);
    if (page.downloadProgressBar != nullptr) {
        page.downloadProgressBar->setRange(0, 0);
    }
    if (page.runnerWarningWidget != nullptr) {
        page.runnerWarningWidget->setMessageType(KMessageWidget::Information);
        page.runnerWarningWidget->setText(i18n("Downloading %1 from GitHub Releases...", ExportTemplateDownloader::releaseAssetNameForTarget(page.target)));
        page.runnerWarningWidget->animatedShow();
    }

    m_downloader->startDownload(page.target);
}

void ExportDialog::setDownloadUiActive(TargetPage &page, bool active)
{
    if (page.downloadProgressRow != nullptr) {
        page.downloadProgressRow->setVisible(active);
    }
}

void ExportDialog::setAllDownloadActionsEnabled(bool enabled)
{
    for (TargetPage &page : m_pages) {
        if (page.downloadRunnerAction != nullptr) {
            page.downloadRunnerAction->setEnabled(enabled);
        }
    }
}

void ExportDialog::updateRunnerWarning(TargetPage &page)
{
    if (page.runnerWarningWidget == nullptr) {
        return;
    }

    if (m_downloadingPageIndex >= 0 && &page == &m_pages[m_downloadingPageIndex]) {
        return;
    }

    const bool useCpp = (page.executableSourceCombo != nullptr && page.executableSourceCombo->currentData().toInt() == CppExecutableSource);
    const QString runner = selectedRunnerPath(page);
    if (runner.isEmpty()) {
        page.runnerWarningWidget->setMessageType(KMessageWidget::Warning);
        if (useCpp) {
            if (page.downloadRunnerAction != nullptr) {
                page.runnerWarningWidget->removeAction(page.downloadRunnerAction);
            }
            page.runnerWarningWidget->setText(i18n("No built C++ executable found. Build the project first or pick an executable manually."));
        } else if (page.target == exporter::ExportTarget::Windows) {
            if (page.downloadRunnerAction != nullptr && !page.runnerWarningWidget->actions().contains(page.downloadRunnerAction)) {
                page.runnerWarningWidget->addAction(page.downloadRunnerAction);
            }
            page.runnerWarningWidget->setText(
                i18n("kaira_runtime_runner.exe was not found. Download it from GitHub, place it in %1, or select it above.", windowsTemplateInstallDir()));
        } else {
            if (page.downloadRunnerAction != nullptr && !page.runnerWarningWidget->actions().contains(page.downloadRunnerAction)) {
                page.runnerWarningWidget->addAction(page.downloadRunnerAction);
            }
            page.runnerWarningWidget->setText(i18n("Could not auto-detect kaira_runtime_runner. Download it from GitHub or select an executable manually."));
        }
        page.runnerWarningWidget->animatedShow();
        return;
    }

    const QFileInfo info(runner);
    if (!info.exists() || !info.isFile()) {
        page.runnerWarningWidget->setMessageType(KMessageWidget::Warning);
        if (!useCpp && page.downloadRunnerAction != nullptr && !page.runnerWarningWidget->actions().contains(page.downloadRunnerAction)) {
            page.runnerWarningWidget->addAction(page.downloadRunnerAction);
        }
        page.runnerWarningWidget->setText(i18n("Executable does not exist: %1", runner));
        page.runnerWarningWidget->animatedShow();
        return;
    }

    if (page.downloadRunnerAction != nullptr) {
        page.runnerWarningWidget->removeAction(page.downloadRunnerAction);
    }
    page.runnerWarningWidget->hide();
}

ExportDialog::TargetPage *ExportDialog::currentTargetPage()
{
    KPageWidgetItem *item = currentPage();
    for (TargetPage &page : m_pages) {
        if (page.pageItem == item) {
            return &page;
        }
    }
    return m_pages.isEmpty() ? nullptr : &m_pages.first();
}

const ExportDialog::TargetPage *ExportDialog::currentTargetPage() const
{
    KPageWidgetItem *item = currentPage();
    for (const TargetPage &page : m_pages) {
        if (page.pageItem == item) {
            return &page;
        }
    }
    return m_pages.isEmpty() ? nullptr : &m_pages.first();
}

QString ExportDialog::configGroupName() const
{
    const QString canonical = QFileInfo(m_projectDir).absoluteFilePath();
    const QByteArray hash = QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString::fromLatin1(hash.left(16));
}

QString ExportDialog::defaultRunnerForTarget(exporter::ExportTarget target) const
{
    if (target == exporter::nativeExportTarget() && !m_defaultRunnerPath.isEmpty()) {
        return m_defaultRunnerPath;
    }
    return exporter::findExportRunner(target);
}

QString ExportDialog::normalizedOutputPath(const TargetPage &page) const
{
    QString path = page.outputRequester->text().trimmed();
    if (path.isEmpty()) {
        return {};
    }

    if (page.target == exporter::ExportTarget::AssetPack && !isArchivePath(path)) {
        path += QStringLiteral(".zip");
    }
    return path;
}

QString ExportDialog::selectedRunnerPath(const TargetPage &page) const
{
    if (page.runnerRequester == nullptr) {
        return {};
    }

    const QString explicitPath = page.runnerRequester->text().trimmed();
    if (!explicitPath.isEmpty()) {
        return explicitPath;
    }
    if (page.executableSourceCombo != nullptr && page.executableSourceCombo->currentData().toInt() == CppExecutableSource) {
        return m_cppExecutablePath;
    }
    return defaultRunnerForTarget(page.target);
}

QStringList ExportDialog::currentExcludes(const TargetPage &page) const
{
    QStringList excludes;
    for (int i = 0; i < page.excludeList->count(); ++i) {
        const QString itemText = page.excludeList->item(i)->text().trimmed();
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
    const TargetPage *page = currentTargetPage();
    if (page == nullptr) {
        return;
    }

    const QString outputPath = normalizedOutputPath(*page);
    if (outputPath.isEmpty()) {
        KMessageBox::error(this, i18n("Choose an output destination before exporting."), i18n("Export Game"));
        return;
    }

    const bool isStandalone = (page->target != exporter::ExportTarget::AssetPack);
    const QString runnerPath = isStandalone ? selectedRunnerPath(*page) : QString();
    if (isStandalone) {
        const QFileInfo runnerInfo(runnerPath);
        if (runnerPath.isEmpty() || !runnerInfo.exists() || !runnerInfo.isFile()) {
            KMessageBox::error(this, i18n("Select a valid runtime executable to bundle with the standalone export."), i18n("Export Game"));
            return;
        }
    }

    m_result.target = page->target;
    m_result.mode = isStandalone ? exporter::ExportMode::Standalone : exporter::ExportMode::AssetPack;
    m_result.outputPath = outputPath;
    m_result.runnerPath = isStandalone ? QFileInfo(runnerPath).absoluteFilePath() : QString();
    if (isStandalone) {
        const QString runnerHint = (page->target == exporter::ExportTarget::Windows) ? QStringLiteral("kaira_runtime_runner.exe") : m_result.runnerPath;
        m_result.executableName = exporter::sanitizeExecutableName(QString::fromStdString(m_project.name), runnerHint);
        m_result.embedIcon = (page->embedIconCheck == nullptr) || page->embedIconCheck->isChecked();
        m_result.iconPath = (page->iconRequester != nullptr) ? page->iconRequester->text().trimmed() : QString();
    } else {
        m_result.executableName.clear();
        m_result.embedIcon = false;
        m_result.iconPath.clear();
    }
    m_result.extraExcludes = currentExcludes(*page);
    m_result.cookAssets = page->cookCheck->isChecked();
    m_result.validateProject = page->validateCheck->isChecked();
    m_result.runAfterExport = page->runAfterExportCheck->isEnabled() && page->runAfterExportCheck->isChecked();

    saveSettings();
    KPageDialog::accept();
}
