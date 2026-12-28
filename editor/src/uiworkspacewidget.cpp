// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "uiworkspacewidget.h"

#include <KDirWatch>
#include <KLocalizedString>

#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSize>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{

QStringList findLinkedRcssFiles(const QString &rmlPath)
{
    QStringList linked;
    QFile file(rmlPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return linked;
    }

    const QString content = QString::fromUtf8(file.readAll());
    static const QRegularExpression kLinkRegex(QStringLiteral(R"(<link\b[^>]*href\s*=\s*["']([^"']+\.rcss)["'])"), QRegularExpression::CaseInsensitiveOption);
    const QDir baseDir = QFileInfo(rmlPath).absoluteDir();

    auto it = kLinkRegex.globalMatch(content);
    while (it.hasNext()) {
        const QString href = it.next().captured(1).trimmed();
        if (href.isEmpty() || href.startsWith(QLatin1Char('?'))) {
            continue;
        }
        const QString resolved = QFileInfo(href).isAbsolute() ? href : baseDir.filePath(href);
        if (QFileInfo::exists(resolved)) {
            linked.append(QFileInfo(resolved).absoluteFilePath());
        }
    }
    return linked;
}

QString typeToString(UiDataValueType type)
{
    switch (type) {
    case UiDataValueType::Bool:
        return QStringLiteral("bool");
    case UiDataValueType::Int:
        return QStringLiteral("int");
    case UiDataValueType::Double:
        return QStringLiteral("double");
    case UiDataValueType::String:
    default:
        return QStringLiteral("string");
    }
}

UiDataValueType stringToType(const QString &text)
{
    const QString lower = text.trimmed().toLower();
    if (lower == QStringLiteral("bool")) {
        return UiDataValueType::Bool;
    }
    if (lower == QStringLiteral("int")) {
        return UiDataValueType::Int;
    }
    if (lower == QStringLiteral("double")) {
        return UiDataValueType::Double;
    }
    return UiDataValueType::String;
}

bool isFontFile(const QString &path)
{
    static const QStringList kFontSuffixes = {
        QStringLiteral("ttf"),
        QStringLiteral("otf"),
        QStringLiteral("ttc"),
        QStringLiteral("woff"),
        QStringLiteral("woff2"),
    };
    return kFontSuffixes.contains(QFileInfo(path).suffix().toLower());
}

} // namespace

UiWorkspaceWidget::UiWorkspaceWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_fileWatch = new KDirWatch(this);
    connect(m_fileWatch, &KDirWatch::dirty, this, &UiWorkspaceWidget::onWatchedFileChanged);
    connect(m_fileWatch, &KDirWatch::created, this, &UiWorkspaceWidget::onWatchedFileChanged);

    auto *toolbarHost = new QWidget(this);
    setupToolbar(toolbarHost);
    rootLayout->addWidget(toolbarHost);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(createPreviewPanel(splitter));
    splitter->addWidget(createSidebarPanel(splitter));
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({860, 320});
    rootLayout->addWidget(splitter, 1);

    connect(m_previewWindow, &UiPreviewWindow::fontMetadataLoaded, this, &UiWorkspaceWidget::onFontMetadataLoaded);
    connect(m_previewWindow, &UiPreviewWindow::uiEventTriggered, this, [this](const QString &eventName, const QString &argsText) {
        if (m_eventLog == nullptr) {
            return;
        }
        const QString line = argsText.isEmpty() ? eventName : QStringLiteral("%1(%2)").arg(eventName, argsText);
        m_eventLog->appendPlainText(line);
    });
    connect(m_previewWindow, &UiPreviewWindow::previewError, this, &UiWorkspaceWidget::previewError);

    updateHeaderLabel();
}

UiWorkspaceWidget::~UiWorkspaceWidget() = default;

void UiWorkspaceWidget::setupToolbar(QWidget *parent)
{
    auto *layout = new QHBoxLayout(parent);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(4);

    m_openButton = new QToolButton(parent);
    m_openButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    m_openButton->setText(i18n("Open..."));
    m_openButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_openButton->setAutoRaise(true);
    connect(m_openButton, &QToolButton::clicked, this, &UiWorkspaceWidget::onOpenFile);
    layout->addWidget(m_openButton);

    m_reloadButton = new QToolButton(parent);
    m_reloadButton->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    m_reloadButton->setToolTip(i18n("Reload Preview"));
    m_reloadButton->setAutoRaise(true);
    connect(m_reloadButton, &QToolButton::clicked, this, &UiWorkspaceWidget::onReload);
    layout->addWidget(m_reloadButton);

    m_autoReloadButton = new QToolButton(parent);
    m_autoReloadButton->setIcon(QIcon::fromTheme(QStringLiteral("media-playlist-repeat")));
    m_autoReloadButton->setText(i18n("Auto-reload"));
    m_autoReloadButton->setCheckable(true);
    m_autoReloadButton->setChecked(true);
    m_autoReloadButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_autoReloadButton->setAutoRaise(true);
    layout->addWidget(m_autoReloadButton);

    m_themeToggleButton = new QToolButton(parent);
    m_themeToggleButton->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-theme")));
    m_themeToggleButton->setText(i18n("Default Theme"));
    m_themeToggleButton->setCheckable(true);
    m_themeToggleButton->setChecked(true);
    m_themeToggleButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_themeToggleButton->setAutoRaise(true);
    connect(m_themeToggleButton, &QToolButton::toggled, this, &UiWorkspaceWidget::onDefaultThemeToggled);
    layout->addWidget(m_themeToggleButton);

    m_resolutionCombo = new QComboBox(parent);
    m_resolutionCombo->addItem(i18n("Fit Window"), QSize());
    m_resolutionCombo->addItem(QStringLiteral("1280x720"), QSize(1280, 720));
    m_resolutionCombo->addItem(QStringLiteral("1920x1080"), QSize(1920, 1080));
    m_resolutionCombo->addItem(QStringLiteral("960x540"), QSize(960, 540));
    m_resolutionCombo->addItem(QStringLiteral("640x360"), QSize(640, 360));
    connect(m_resolutionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &UiWorkspaceWidget::onResolutionPresetChanged);
    layout->addWidget(m_resolutionCombo);

    m_activeFileLabel = new QLabel(parent);
    m_activeFileLabel->setMinimumWidth(120);
    layout->addWidget(m_activeFileLabel, 1);

    m_editSourceButton = new QToolButton(parent);
    m_editSourceButton->setIcon(QIcon::fromTheme(QStringLiteral("document-edit")));
    m_editSourceButton->setText(i18n("Edit Source"));
    m_editSourceButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_editSourceButton->setAutoRaise(true);
    m_editSourceButton->setEnabled(false);
    connect(m_editSourceButton, &QToolButton::clicked, this, &UiWorkspaceWidget::onEditSource);
    layout->addWidget(m_editSourceButton);
}

QWidget *UiWorkspaceWidget::createPreviewPanel(QWidget *parent)
{
    m_previewFrame = new QWidget(parent);
    auto *layout = new QVBoxLayout(m_previewFrame);
    layout->setContentsMargins(4, 2, 4, 4);
    layout->setAlignment(Qt::AlignCenter);

    m_previewWindow = new UiPreviewWindow();
    m_previewContainer = QWidget::createWindowContainer(m_previewWindow, m_previewFrame);
    m_previewContainer->setObjectName(QStringLiteral("UiPreviewContainer"));
    m_previewContainer->setFocusPolicy(Qt::StrongFocus);
    m_previewContainer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    layout->addWidget(m_previewContainer, 1);

    return m_previewFrame;
}

QWidget *UiWorkspaceWidget::createSidebarPanel(QWidget *parent)
{
    auto *tabs = new QTabWidget(parent);
    tabs->setMinimumWidth(260);
    tabs->addTab(createFontsTab(tabs), i18n("Fonts"));
    tabs->addTab(createDataModelTab(tabs), i18n("Data Model"));
    tabs->addTab(createEventsTab(tabs), i18n("Events"));
    return tabs;
}

QWidget *UiWorkspaceWidget::createFontsTab(QWidget *parent)
{
    auto *widget = new QWidget(parent);
    auto *layout = new QVBoxLayout(widget);

    m_fontList = new QListWidget(widget);
    layout->addWidget(m_fontList, 1);

    auto *buttonRow = new QHBoxLayout();
    auto *addButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Font..."), widget);
    auto *removeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("Remove"), widget);
    connect(addButton, &QPushButton::clicked, this, &UiWorkspaceWidget::onAddFont);
    connect(removeButton, &QPushButton::clicked, this, &UiWorkspaceWidget::onRemoveFont);
    buttonRow->addWidget(addButton);
    buttonRow->addWidget(removeButton);
    layout->addLayout(buttonRow);

    auto *sampleLabel = new QLabel(i18n("Specimen Sample Text:"), widget);
    layout->addWidget(sampleLabel);

    m_sampleTextEdit = new QLineEdit(QStringLiteral("The quick brown fox jumps over the lazy dog 0123456789"), widget);
    connect(m_sampleTextEdit, &QLineEdit::textChanged, this, &UiWorkspaceWidget::onSampleTextChanged);
    layout->addWidget(m_sampleTextEdit);

    m_fontMetaLabel = new QLabel(i18n("Select or open a font to inspect FreeType metrics."), widget);
    m_fontMetaLabel->setWordWrap(true);
    m_fontMetaLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_fontMetaLabel);

    return widget;
}

QWidget *UiWorkspaceWidget::createDataModelTab(QWidget *parent)
{
    auto *widget = new QWidget(parent);
    auto *layout = new QVBoxLayout(widget);

    auto *modelRow = new QHBoxLayout();
    m_modelSelector = new QComboBox(widget);
    connect(m_modelSelector, &QComboBox::currentTextChanged, this, &UiWorkspaceWidget::onActiveModelChanged);
    auto *newModelButton = new QToolButton(widget);
    newModelButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    newModelButton->setToolTip(i18n("Create Data Model"));
    connect(newModelButton, &QToolButton::clicked, this, &UiWorkspaceWidget::onCreateDataModel);
    auto *removeModelButton = new QToolButton(widget);
    removeModelButton->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
    removeModelButton->setToolTip(i18n("Remove Data Model"));
    connect(removeModelButton, &QToolButton::clicked, this, &UiWorkspaceWidget::onRemoveDataModel);

    modelRow->addWidget(m_modelSelector, 1);
    modelRow->addWidget(newModelButton);
    modelRow->addWidget(removeModelButton);
    layout->addLayout(modelRow);

    m_dataTable = new QTableWidget(0, 3, widget);
    m_dataTable->setHorizontalHeaderLabels({i18n("Key"), i18n("Type"), i18n("Value")});
    m_dataTable->horizontalHeader()->setStretchLastSection(true);
    connect(m_dataTable, &QTableWidget::cellChanged, this, &UiWorkspaceWidget::onDataRowChanged);
    layout->addWidget(m_dataTable, 1);

    auto *rowButtons = new QHBoxLayout();
    auto *addRowButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Row"), widget);
    auto *removeRowButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("Remove Row"), widget);
    connect(addRowButton, &QPushButton::clicked, this, &UiWorkspaceWidget::onAddDataRow);
    connect(removeRowButton, &QPushButton::clicked, this, &UiWorkspaceWidget::onRemoveDataRow);
    rowButtons->addWidget(addRowButton);
    rowButtons->addWidget(removeRowButton);
    layout->addLayout(rowButtons);

    return widget;
}

QWidget *UiWorkspaceWidget::createEventsTab(QWidget *parent)
{
    auto *widget = new QWidget(parent);
    auto *layout = new QVBoxLayout(widget);

    m_eventLog = new QPlainTextEdit(widget);
    m_eventLog->setReadOnly(true);
    layout->addWidget(m_eventLog, 1);

    auto *emitRow = new QHBoxLayout();
    m_emitEventEdit = new QLineEdit(widget);
    m_emitEventEdit->setPlaceholderText(i18n("Event name..."));
    auto *emitButton = new QPushButton(i18n("Emit"), widget);
    connect(emitButton, &QPushButton::clicked, this, &UiWorkspaceWidget::onEmitEvent);
    connect(m_emitEventEdit, &QLineEdit::returnPressed, this, &UiWorkspaceWidget::onEmitEvent);
    emitRow->addWidget(m_emitEventEdit, 1);
    emitRow->addWidget(emitButton);
    layout->addLayout(emitRow);

    auto *clearButton = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-clear")), i18n("Clear Log"), widget);
    connect(clearButton, &QPushButton::clicked, m_eventLog, &QPlainTextEdit::clear);
    layout->addWidget(clearButton);

    return widget;
}

void UiWorkspaceWidget::setProjectRoot(const QString &path)
{
    m_projectRoot = QFileInfo(path).absoluteFilePath();
    m_previewWindow->setProjectRoot(m_projectRoot);
    scanProjectFonts();
}

void UiWorkspaceWidget::clearProjectRoot()
{
    m_projectRoot.clear();
    m_activePath.clear();
    m_fonts.clear();
    m_fontList->clear();
    m_previewWindow->setProjectRoot(QString());
    m_previewWindow->clearPreview();
    updateWatchList();
    updateHeaderLabel();
}

void UiWorkspaceWidget::previewDocument(const QString &path)
{
    m_activePath = QFileInfo(path).absoluteFilePath();
    m_previewWindow->loadDocument(m_activePath);
    updateWatchList();
    updateHeaderLabel();
}

void UiWorkspaceWidget::previewFont(const QString &path)
{
    m_activePath = QFileInfo(path).absoluteFilePath();
    m_previewWindow->loadFontPreview(m_activePath);
    updateWatchList();
    updateHeaderLabel();
}

void UiWorkspaceWidget::reloadIfWatching(const QString &path)
{
    if (m_activePath.isEmpty() || m_autoReloadButton == nullptr || !m_autoReloadButton->isChecked()) {
        return;
    }
    const QString absPath = QFileInfo(path).absoluteFilePath();
    if (absPath == m_activePath || m_watchedPaths.contains(absPath)) {
        m_previewWindow->reload();
    }
}

void UiWorkspaceWidget::onOpenFile()
{
    const QString startDir = m_projectRoot.isEmpty() ? QDir::homePath() : m_projectRoot;
    const QString path = QFileDialog::getOpenFileName(this,
                                                      i18n("Open UI Document or Font"),
                                                      startDir,
                                                      i18n("UI Documents & Fonts (*.rml *.ttf *.otf *.ttc);;RML Documents (*.rml);;Fonts (*.ttf *.otf *.ttc)"));
    if (path.isEmpty()) {
        return;
    }
    if (isFontFile(path)) {
        previewFont(path);
    } else {
        previewDocument(path);
    }
}

void UiWorkspaceWidget::onReload()
{
    updateWatchList();
    m_previewWindow->reload();
}

void UiWorkspaceWidget::onEditSource()
{
    if (!m_activePath.isEmpty() && !isFontFile(m_activePath)) {
        Q_EMIT editSourceRequested(m_activePath);
    }
}

void UiWorkspaceWidget::onDefaultThemeToggled(bool checked)
{
    m_previewWindow->setDefaultThemeEnabled(checked);
}

void UiWorkspaceWidget::onResolutionPresetChanged(int)
{
    applyResolutionPreset();
}

void UiWorkspaceWidget::applyResolutionPreset()
{
    if (m_resolutionCombo == nullptr || m_previewContainer == nullptr) {
        return;
    }
    const QSize target = m_resolutionCombo->currentData().toSize();
    if (!target.isValid()) {
        m_previewContainer->setMinimumSize(0, 0);
        m_previewContainer->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        m_previewContainer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    } else {
        m_previewContainer->setFixedSize(target);
    }
}

void UiWorkspaceWidget::onAddFont()
{
    const QString startDir = m_projectRoot.isEmpty() ? QDir::homePath() : m_projectRoot;
    const QString path = QFileDialog::getOpenFileName(this, i18n("Add Preview Font"), startDir, i18n("Fonts (*.ttf *.otf *.ttc)"));
    if (path.isEmpty()) {
        return;
    }
    const QString absPath = QFileInfo(path).absoluteFilePath();
    for (const auto &entry : m_fonts) {
        if (entry.path == absPath) {
            return;
        }
    }
    m_fonts.append({absPath, false});
    m_fontList->addItem(QFileInfo(absPath).fileName());
    m_fontList->item(m_fontList->count() - 1)->setToolTip(absPath);
    pushFontsToPreview();
}

void UiWorkspaceWidget::onRemoveFont()
{
    const int row = m_fontList->currentRow();
    if (row < 0 || row >= m_fonts.size()) {
        return;
    }
    m_fonts.removeAt(row);
    delete m_fontList->takeItem(row);
    pushFontsToPreview();
}

void UiWorkspaceWidget::onFontMetadataLoaded(const UiFontMetadataInfo &info)
{
    m_fontMetaLabel->setText(i18n("Family: %1\nStyle: %2\nFaces: %3\nGlyphs: %4\nUnits/Em: %5\nAscender: %6\nDescender: %7\nLine Height: %8",
                                  info.familyName,
                                  info.styleName,
                                  info.numFaces,
                                  info.numGlyphs,
                                  info.unitsPerEm,
                                  info.ascender,
                                  info.descender,
                                  info.height));
}

void UiWorkspaceWidget::onSampleTextChanged(const QString &text)
{
    m_previewWindow->setSampleText(text);
}

void UiWorkspaceWidget::onCreateDataModel()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, i18n("New Data Model"), i18n("Model name:"), QLineEdit::Normal, QStringLiteral("hud"), &ok).trimmed();
    if (!ok || name.isEmpty() || m_dataModels.contains(name)) {
        return;
    }
    m_dataModels.insert(name, {});
    m_modelSelector->addItem(name);
    m_modelSelector->setCurrentText(name);
    pushDataModelsToPreview();
}

void UiWorkspaceWidget::onRemoveDataModel()
{
    const QString name = m_modelSelector->currentText();
    if (name.isEmpty()) {
        return;
    }
    m_dataModels.remove(name);
    m_modelSelector->removeItem(m_modelSelector->currentIndex());
    populateDataModelTable(m_modelSelector->currentText());
    pushDataModelsToPreview();
}

void UiWorkspaceWidget::onActiveModelChanged(const QString &modelName)
{
    populateDataModelTable(modelName);
}

void UiWorkspaceWidget::onAddDataRow()
{
    const QString modelName = m_modelSelector->currentText();
    if (modelName.isEmpty()) {
        return;
    }
    m_dataModels[modelName].append({QStringLiteral("key"), UiDataValueType::String, QStringLiteral("value")});
    populateDataModelTable(modelName);
    pushDataModelsToPreview();
}

void UiWorkspaceWidget::onRemoveDataRow()
{
    const QString modelName = m_modelSelector->currentText();
    const int row = m_dataTable->currentRow();
    if (modelName.isEmpty() || row < 0 || row >= m_dataModels[modelName].size()) {
        return;
    }
    m_dataModels[modelName].removeAt(row);
    populateDataModelTable(modelName);
    pushDataModelsToPreview();
}

void UiWorkspaceWidget::onDataRowChanged(int row, int column)
{
    if (m_updatingDataTable) {
        return;
    }
    const QString modelName = m_modelSelector->currentText();
    if (modelName.isEmpty() || row < 0 || row >= m_dataModels[modelName].size()) {
        return;
    }
    QTableWidgetItem *item = m_dataTable->item(row, column);
    if (item == nullptr) {
        return;
    }
    auto &entry = m_dataModels[modelName][row];
    if (column == 0) {
        entry.key = item->text().trimmed();
    } else if (column == 1) {
        entry.type = stringToType(item->text());
    } else if (column == 2) {
        entry.rawValue = item->text();
    }
    pushDataModelsToPreview();
}

void UiWorkspaceWidget::onEmitEvent()
{
    const QString eventName = m_emitEventEdit->text().trimmed();
    if (eventName.isEmpty()) {
        return;
    }
    m_previewWindow->emitCustomEvent(eventName);
}

void UiWorkspaceWidget::onWatchedFileChanged(const QString &path)
{
    reloadIfWatching(path);
}

void UiWorkspaceWidget::updateWatchList()
{
    for (const QString &oldPath : m_watchedPaths) {
        m_fileWatch->removeFile(oldPath);
    }
    m_watchedPaths.clear();

    if (m_activePath.isEmpty()) {
        return;
    }

    m_watchedPaths.append(m_activePath);
    if (!isFontFile(m_activePath)) {
        m_watchedPaths.append(findLinkedRcssFiles(m_activePath));
    }
    m_watchedPaths.removeDuplicates();

    for (const QString &path : m_watchedPaths) {
        if (QFileInfo::exists(path)) {
            m_fileWatch->addFile(path);
        }
    }
}

void UiWorkspaceWidget::scanProjectFonts()
{
    m_fonts.clear();
    m_fontList->clear();

    if (m_projectRoot.isEmpty()) {
        return;
    }

    const QString fontsDir = QDir(m_projectRoot).filePath(QStringLiteral("fonts"));
    if (!QDir(fontsDir).exists()) {
        return;
    }

    QDirIterator it(fontsDir, {QStringLiteral("*.ttf"), QStringLiteral("*.otf"), QStringLiteral("*.ttc")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString fontPath = QFileInfo(it.next()).absoluteFilePath();
        m_fonts.append({fontPath, false});
        auto *item = new QListWidgetItem(QFileInfo(fontPath).fileName(), m_fontList);
        item->setToolTip(fontPath);
    }
    pushFontsToPreview();
}

void UiWorkspaceWidget::pushFontsToPreview()
{
    m_previewWindow->setPreviewFonts(m_fonts);
}

void UiWorkspaceWidget::pushDataModelsToPreview()
{
    m_previewWindow->setDataModels(m_dataModels);
}

void UiWorkspaceWidget::populateDataModelTable(const QString &modelName)
{
    m_updatingDataTable = true;
    m_dataTable->setRowCount(0);

    if (!modelName.isEmpty() && m_dataModels.contains(modelName)) {
        const auto &entries = m_dataModels[modelName];
        m_dataTable->setRowCount(entries.size());
        for (int i = 0; i < entries.size(); ++i) {
            m_dataTable->setItem(i, 0, new QTableWidgetItem(entries[i].key));
            m_dataTable->setItem(i, 1, new QTableWidgetItem(typeToString(entries[i].type)));
            m_dataTable->setItem(i, 2, new QTableWidgetItem(entries[i].rawValue));
        }
    }

    m_updatingDataTable = false;
}

void UiWorkspaceWidget::updateHeaderLabel()
{
    if (m_activePath.isEmpty()) {
        m_activeFileLabel->setText(i18n("No file loaded"));
        m_editSourceButton->setEnabled(false);
        return;
    }
    m_activeFileLabel->setText(QFileInfo(m_activePath).fileName());
    m_activeFileLabel->setToolTip(m_activePath);
    m_editSourceButton->setEnabled(!isFontFile(m_activePath));
}
