// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "filesystemwidget.h"
#include "assetmetadataprovider.h"
#include "cppprojecttemplate.h"
#include "jobmanager.h"
#include "projectbuilder.h"
#include "thumbnailprovider.h"

#include <kaira/runtime/ui_context.hpp>
#include <kaira/shared/scene.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KIO/DeleteOrTrashJob>
#include <KIO/JobUiDelegateFactory>
#include <KIO/MkdirJob>
#include <KIO/OpenFileManagerWindowJob>
#include <KLocalizedString>
#include <KMessageBox>

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QProcess>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
QString formatMetadataTooltip(const AssetMetadata &meta)
{
    QStringList lines;
    if (!meta.typeName.isEmpty()) {
        lines.append(meta.typeName);
    }
    lines.append(QLocale().formattedDataSize(meta.fileSizeBytes));
    for (const auto &[name, value] : meta.properties) {
        lines.append(QStringLiteral("%1: %2").arg(name, value));
    }
    return lines.join(QLatin1Char('\n'));
}

class ThumbnailProxyModel : public QSortFilterProxyModel
{
public:
    ThumbnailProxyModel(QFileSystemModel *fsModel, ThumbnailProvider *thumbnails, AssetMetadataProvider *metadata, QObject *parent = nullptr)
        : QSortFilterProxyModel(parent)
        , m_fsModel(fsModel)
        , m_thumbnails(thumbnails)
        , m_metadata(metadata)
    {
    }

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override
    {
        if (index.isValid() && index.column() == 0 && m_fsModel != nullptr) {
            const QModelIndex sourceIndex = mapToSource(index);
            const QString path = m_fsModel->filePath(sourceIndex);

            if (role == Qt::DecorationRole && m_thumbnails != nullptr) {
                const QIcon thumb = m_thumbnails->thumbnailForFile(path);
                if (!thumb.isNull()) {
                    return thumb;
                }
            } else if (role == Qt::ToolTipRole && m_metadata != nullptr) {
                if (const auto meta = m_metadata->cachedMetadata(path)) {
                    return formatMetadataTooltip(*meta);
                }
            }
        }
        return QSortFilterProxyModel::data(index, role);
    }

private:
    QFileSystemModel *m_fsModel = nullptr;
    ThumbnailProvider *m_thumbnails = nullptr;
    AssetMetadataProvider *m_metadata = nullptr;
};
} // namespace

FileSystemWidget::FileSystemWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    auto *toolbarLayout = new QHBoxLayout();
    toolbarLayout->setContentsMargins(4, 4, 4, 2);
    toolbarLayout->setSpacing(2);

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText(i18n("Filter files..."));
    m_filterEdit->setClearButtonEnabled(true);
    toolbarLayout->addWidget(m_filterEdit, 1);

    m_collapseButton = new QToolButton(this);
    m_collapseButton->setIcon(QIcon::fromTheme(QStringLiteral("view-list-tree")));
    m_collapseButton->setToolTip(i18n("Collapse All"));
    m_collapseButton->setAutoRaise(true);
    toolbarLayout->addWidget(m_collapseButton);

    m_newButton = new QToolButton(this);
    m_newButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    m_newButton->setToolTip(i18n("Create New..."));
    m_newButton->setPopupMode(QToolButton::InstantPopup);
    m_newButton->setAutoRaise(true);

    auto *newMenu = new QMenu(m_newButton);
    newMenu->addAction(QIcon::fromTheme(QStringLiteral("folder-new")), i18n("New Folder..."), this, &FileSystemWidget::onNewFolder);
    newMenu->addAction(QIcon::fromTheme(QStringLiteral("document-new")), i18n("New Scene..."), this, &FileSystemWidget::onNewScene);
    newMenu->addAction(QIcon::fromTheme(QStringLiteral("text-x-lua")), i18n("New Lua Script..."), this, &FileSystemWidget::onNewScript);
    m_newCppModuleAction =
        newMenu->addAction(QIcon::fromTheme(QStringLiteral("text-x-c++src")), i18n("New C++ Class/Module..."), this, &FileSystemWidget::onNewCppModule);
    m_createCppStarterAction =
        newMenu->addAction(QIcon::fromTheme(QStringLiteral("run-build")), i18n("Create Starter C++ Setup..."), this, &FileSystemWidget::onCreateCppStarter);
    m_newCppModuleAction->setVisible(m_cppEnabled);
    m_createCppStarterAction->setVisible(m_cppEnabled);
    newMenu->addAction(QIcon::fromTheme(QStringLiteral("text-xml")), i18n("New UI Document..."), this, &FileSystemWidget::onNewUiDocument);
    newMenu->addAction(QIcon::fromTheme(QStringLiteral("text-css")), i18n("New UI Stylesheet..."), this, &FileSystemWidget::onNewUiStylesheet);
    newMenu->addAction(QIcon::fromTheme(QStringLiteral("document-new-from-template")),
                       i18n("New Template Override..."),
                       this,
                       &FileSystemWidget::onNewTemplateOverride);
    newMenu->addSeparator();
    newMenu->addAction(QIcon::fromTheme(QStringLiteral("document-import")), i18n("Import Assets..."), this, &FileSystemWidget::onImportAssets);
    m_newButton->setMenu(newMenu);
    toolbarLayout->addWidget(m_newButton);

    layout->addLayout(toolbarLayout);

    m_model = new QFileSystemModel(this);
    m_model->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot);
    m_model->setReadOnly(false);

    m_thumbnails = new ThumbnailProvider(24, this);
    m_metadataProvider = new AssetMetadataProvider(this);
    m_proxyModel = new ThumbnailProxyModel(m_model, m_thumbnails, m_metadataProvider, this);
    m_proxyModel->setSourceModel(m_model);
    m_proxyModel->setRecursiveFilteringEnabled(true);
    m_proxyModel->setFilterCaseSensitivity(Qt::CaseInsensitive);

    connect(m_thumbnails, &ThumbnailProvider::thumbnailReady, this, [this](const QString &filePath) {
        const QModelIndex sourceIndex = m_model->index(filePath);
        if (!sourceIndex.isValid()) {
            return;
        }
        const QModelIndex proxyIndex = m_proxyModel->mapFromSource(sourceIndex);
        if (proxyIndex.isValid()) {
            Q_EMIT m_proxyModel->dataChanged(proxyIndex, proxyIndex, {Qt::DecorationRole});
        }
    });

    connect(m_metadataProvider, &AssetMetadataProvider::metadataReady, this, [this](const QString &filePath) {
        const QModelIndex sourceIndex = m_model->index(filePath);
        if (sourceIndex.isValid()) {
            const QModelIndex proxyIndex = m_proxyModel->mapFromSource(sourceIndex);
            if (proxyIndex.isValid()) {
                Q_EMIT m_proxyModel->dataChanged(proxyIndex, proxyIndex, {Qt::ToolTipRole});
            }
        }
        if (filePath == m_selectedFilePath) {
            if (const auto meta = m_metadataProvider->cachedMetadata(filePath)) {
                displayMetadata(filePath, *meta);
            }
        }
    });

    m_treeView = new QTreeView(this);
    m_treeView->setModel(m_proxyModel);
    m_treeView->setHeaderHidden(true);
    m_treeView->setAnimated(true);
    m_treeView->setUniformRowHeights(true);
    m_treeView->setDragEnabled(true);
    m_treeView->setEditTriggers(QAbstractItemView::EditKeyPressed);
    m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);

    // hide size, type, and modified date columns to keep the dock compact
    for (int col = 1; col < m_model->columnCount(); ++col) {
        m_treeView->setColumnHidden(col, true);
    }

    auto *emptyLabel = new QLabel(i18n("No project open"), this);
    emptyLabel->setAlignment(Qt::AlignCenter);
    emptyLabel->setEnabled(false);

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(emptyLabel);
    m_stack->addWidget(m_treeView);
    layout->addWidget(m_stack, 1);

    m_metadataPanel = new QWidget(this);
    auto *metaLayout = new QVBoxLayout(m_metadataPanel);
    metaLayout->setContentsMargins(6, 4, 6, 4);
    metaLayout->setSpacing(2);

    auto *separator = new QFrame(m_metadataPanel);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);
    metaLayout->addWidget(separator);

    m_metadataLabel = new QLabel(m_metadataPanel);
    m_metadataLabel->setWordWrap(true);
    m_metadataLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    metaLayout->addWidget(m_metadataLabel);
    m_metadataPanel->setVisible(false);
    layout->addWidget(m_metadataPanel);

    connect(m_filterEdit, &QLineEdit::textChanged, this, &FileSystemWidget::onFilterChanged);
    connect(m_collapseButton, &QToolButton::clicked, m_treeView, &QTreeView::collapseAll);
    connect(m_treeView, &QTreeView::doubleClicked, this, &FileSystemWidget::onDoubleClicked);
    connect(m_treeView, &QTreeView::customContextMenuRequested, this, &FileSystemWidget::onContextMenuRequested);
    connect(m_treeView->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &current, const QModelIndex &) {
        updateMetadataPanel(filePathForProxyIndex(current));
    });

    updateEmptyState();
}

void FileSystemWidget::setRootPath(const QString &path)
{
    m_rootPath = QFileInfo(path).absoluteFilePath();
    if (m_rootPath.isEmpty()) {
        clearRootPath();
        return;
    }

    const QModelIndex sourceRoot = m_model->setRootPath(m_rootPath);
    const QModelIndex proxyRoot = m_proxyModel->mapFromSource(sourceRoot);
    m_treeView->setRootIndex(proxyRoot);
    m_filterEdit->clear();
    updateEmptyState();
}

void FileSystemWidget::clearRootPath()
{
    m_rootPath.clear();
    m_filterEdit->clear();
    m_treeView->setRootIndex(QModelIndex());
    updateEmptyState();
}

void FileSystemWidget::setCppEnabled(bool enabled)
{
    m_cppEnabled = enabled;
    if (m_newCppModuleAction != nullptr) {
        m_newCppModuleAction->setVisible(enabled);
    }
    if (m_createCppStarterAction != nullptr) {
        m_createCppStarterAction->setVisible(enabled);
    }
}

void FileSystemWidget::onFilterChanged(const QString &text)
{
    m_proxyModel->setFilterFixedString(text);
    if (!m_rootPath.isEmpty()) {
        const QModelIndex sourceRoot = m_model->index(m_rootPath);
        m_treeView->setRootIndex(m_proxyModel->mapFromSource(sourceRoot));
    }
    if (!text.isEmpty()) {
        m_treeView->expandAll();
    }
}

void FileSystemWidget::onDoubleClicked(const QModelIndex &proxyIndex)
{
    const QString path = filePathForProxyIndex(proxyIndex);
    if (path.isEmpty()) {
        return;
    }

    const QFileInfo info(path);
    if (!info.isFile()) {
        return;
    }

    const QString suffix = info.suffix().toLower();
    if (suffix == QStringLiteral("kscene")) {
        Q_EMIT sceneOpenRequested(path);
        return;
    }

    static const QStringList kFontExtensions = {
        QStringLiteral("ttf"),
        QStringLiteral("otf"),
        QStringLiteral("ttc"),
        QStringLiteral("woff"),
        QStringLiteral("woff2"),
    };
    if (kFontExtensions.contains(suffix)) {
        Q_EMIT fontPreviewRequested(path);
        return;
    }

    static const QStringList kTextExtensions = {
        QStringLiteral("kaira"), QStringLiteral("rml"),  QStringLiteral("rcss"), QStringLiteral("xml"),  QStringLiteral("css"),  QStringLiteral("glsl"),
        QStringLiteral("vert"),  QStringLiteral("frag"), QStringLiteral("comp"), QStringLiteral("lua"),  QStringLiteral("cpp"),  QStringLiteral("cc"),
        QStringLiteral("cxx"),   QStringLiteral("c"),    QStringLiteral("hpp"),  QStringLiteral("hxx"),  QStringLiteral("hh"),   QStringLiteral("h"),
        QStringLiteral("cmake"), QStringLiteral("py"),   QStringLiteral("js"),   QStringLiteral("json"), QStringLiteral("toml"), QStringLiteral("yaml"),
        QStringLiteral("yml"),   QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("cfg"),  QStringLiteral("ini"),
    };
    if (kTextExtensions.contains(suffix) || info.fileName().compare(QStringLiteral("CMakeLists.txt"), Qt::CaseInsensitive) == 0) {
        Q_EMIT fileOpenRequested(path);
    }
}

void FileSystemWidget::onContextMenuRequested(const QPoint &pos)
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    const QModelIndex index = m_treeView->indexAt(pos);
    const bool hasSelection = index.isValid();

    QMenu menu(this);
    menu.addAction(QIcon::fromTheme(QStringLiteral("folder-new")), i18n("New Folder..."), this, &FileSystemWidget::onNewFolder);
    menu.addAction(QIcon::fromTheme(QStringLiteral("document-new")), i18n("New Scene..."), this, &FileSystemWidget::onNewScene);
    menu.addAction(QIcon::fromTheme(QStringLiteral("text-x-lua")), i18n("New Lua Script..."), this, &FileSystemWidget::onNewScript);
    if (m_cppEnabled) {
        menu.addAction(QIcon::fromTheme(QStringLiteral("text-x-c++src")), i18n("New C++ Class/Module..."), this, &FileSystemWidget::onNewCppModule);
        menu.addAction(QIcon::fromTheme(QStringLiteral("run-build")), i18n("Create Starter C++ Setup..."), this, &FileSystemWidget::onCreateCppStarter);
    }
    menu.addAction(QIcon::fromTheme(QStringLiteral("text-x-csrc")), i18n("New Sprite Shader..."), this, &FileSystemWidget::onNewShader);
    menu.addAction(QIcon::fromTheme(QStringLiteral("text-xml")), i18n("New UI Document..."), this, &FileSystemWidget::onNewUiDocument);
    menu.addAction(QIcon::fromTheme(QStringLiteral("text-css")), i18n("New UI Stylesheet..."), this, &FileSystemWidget::onNewUiStylesheet);
    menu.addAction(QIcon::fromTheme(QStringLiteral("document-new-from-template")),
                   i18n("New Template Override..."),
                   this,
                   &FileSystemWidget::onNewTemplateOverride);
    menu.addAction(QIcon::fromTheme(QStringLiteral("document-import")), i18n("Import Assets..."), this, &FileSystemWidget::onImportAssets);

    if (hasSelection) {
        const QString path = filePathForProxyIndex(index);
        const QFileInfo selectedInfo(path);
        if (selectedInfo.isFile()) {
            const QString suffix = selectedInfo.suffix().toLower();
            menu.addSeparator();
            if (suffix == QStringLiteral("rml")) {
                menu.addAction(QIcon::fromTheme(QStringLiteral("view-preview")), i18n("Preview UI Document"), this, [this, path]() {
                    Q_EMIT uiDocumentPreviewRequested(path);
                });
            } else if (suffix == QStringLiteral("ttf") || suffix == QStringLiteral("otf") || suffix == QStringLiteral("ttc")) {
                menu.addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-font")), i18n("Preview Font"), this, [this, path]() {
                    Q_EMIT fontPreviewRequested(path);
                });
            } else if (suffix == QStringLiteral("frag") || suffix == QStringLiteral("glsl")) {
                menu.addAction(QIcon::fromTheme(QStringLiteral("run-build")), i18n("Compile to .spv"), this, [this, path]() {
                    onCompileShader(path);
                });
            }
            menu.addAction(QIcon::fromTheme(QStringLiteral("document-edit")), i18n("Open in Script Editor"), this, [this, path]() {
                Q_EMIT fileOpenRequested(path);
            });
        }

        menu.addSeparator();
        menu.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename"), this, &FileSystemWidget::onRenameSelected);
        menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18n("Copy Relative Path"), this, &FileSystemWidget::onCopyRelativePath);
        menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("Move to Trash"), this, &FileSystemWidget::onDeleteSelected);
    }

    menu.addSeparator();
    menu.addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18n("Open in File Manager"), this, &FileSystemWidget::onRevealInFileManager);

    menu.exec(m_treeView->viewport()->mapToGlobal(pos));
}

void FileSystemWidget::onNewFolder()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    bool ok = false;
    const QString name = QInputDialog::getText(this, i18n("New Folder"), i18n("Folder name:"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }

    const QString parentDir = selectedDirectory();
    const QUrl targetUrl = QUrl::fromLocalFile(QDir(parentDir).filePath(name));
    auto *job = KIO::mkdir(targetUrl);
    job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, this));
    job->start();
}

void FileSystemWidget::onNewScene()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    bool ok = false;
    QString name = QInputDialog::getText(this, i18n("New Scene"), i18n("Scene name:"), QLineEdit::Normal, QStringLiteral("scene.kscene"), &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }

    if (QFileInfo(name).suffix().isEmpty()) {
        name += QStringLiteral(".kscene");
    }

    const QString targetPath = QDir(selectedDirectory()).filePath(name);
    if (QFileInfo::exists(targetPath)) {
        KMessageBox::error(this, i18n("A file named '%1' already exists.", name), i18n("New Scene"));
        return;
    }

    kaira::shared::Scene emptyScene;
    emptyScene.name = QFileInfo(name).completeBaseName().toStdString();
    const auto result = kaira::shared::saveScene(emptyScene, targetPath.toStdString());
    if (!result.ok) {
        KMessageBox::error(this, i18n("Could not create scene file:\n%1\n\n%2", targetPath, QString::fromStdString(result.error)), i18n("New Scene"));
        return;
    }

    Q_EMIT sceneOpenRequested(targetPath);
}

void FileSystemWidget::onNewScript()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    bool ok = false;
    QString name = QInputDialog::getText(this, i18n("New Lua Script"), i18n("Script name:"), QLineEdit::Normal, QStringLiteral("script.lua"), &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }

    if (QFileInfo(name).suffix().isEmpty()) {
        name += QStringLiteral(".lua");
    }

    const QString targetPath = QDir(selectedDirectory()).filePath(name);
    if (QFileInfo::exists(targetPath)) {
        KMessageBox::error(this, i18n("A file named '%1' already exists.", name), i18n("New Lua Script"));
        return;
    }

    QFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create '%1'.", name), i18n("New Lua Script"));
        return;
    }

    const QByteArray starterTemplate = QByteArrayLiteral(
        "function onReady()\n"
        "end\n\n"
        "function onUpdate(dt)\n"
        "end\n\n"
        "function onFixedUpdate(fixedDt)\n"
        "end\n");
    file.write(starterTemplate);
    file.close();

    Q_EMIT fileOpenRequested(targetPath);
}

void FileSystemWidget::onNewCppModule()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    bool ok = false;
    const QString rawName =
        QInputDialog::getText(this, i18n("New C++ Class/Module"), i18n("Class name:"), QLineEdit::Normal, QStringLiteral("PlayerController"), &ok).trimmed();
    if (!ok || rawName.isEmpty()) {
        return;
    }

    QString className = rawName;
    className.replace(QLatin1Char(' '), QLatin1Char('_'));
    const QString baseFileName = className.toLower();
    const QString headerFileName = baseFileName + QStringLiteral(".hpp");
    const QString sourceFileName = baseFileName + QStringLiteral(".cpp");
    const QString targetDir = selectedDirectory();
    const QString headerPath = QDir(targetDir).filePath(headerFileName);
    const QString sourcePath = QDir(targetDir).filePath(sourceFileName);

    if (QFileInfo::exists(headerPath) || QFileInfo::exists(sourcePath)) {
        KMessageBox::error(this, i18n("A file named '%1' or '%2' already exists.", headerFileName, sourceFileName), i18n("New C++ Class/Module"));
        return;
    }

    QFile headerFile(headerPath);
    if (!headerFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create '%1'.", headerFileName), i18n("New C++ Class/Module"));
        return;
    }
    headerFile.write(cppprojecttemplate::generateHeader(className));
    headerFile.close();

    QFile sourceFile(sourcePath);
    if (!sourceFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create '%1'.", sourceFileName), i18n("New C++ Class/Module"));
        return;
    }
    sourceFile.write(cppprojecttemplate::generateSource(className, headerFileName));
    sourceFile.close();

    Q_EMIT fileOpenRequested(sourcePath);
}

void FileSystemWidget::onCreateCppStarter()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    const QString projectName = QFileInfo(m_rootPath).fileName();
    const QString targetName = ProjectBuilder::sanitizeTargetName(projectName);
    const QString cmakePath = QDir(m_rootPath).filePath(QStringLiteral("CMakeLists.txt"));
    const QString srcDirPath = QDir(m_rootPath).filePath(QStringLiteral("src"));
    const QString mainCppPath = QDir(srcDirPath).filePath(QStringLiteral("main.cpp"));

    if (QFileInfo::exists(cmakePath) || QFileInfo::exists(mainCppPath)) {
        KMessageBox::information(this,
                                 i18n("Starter C++ files already exist in this project (CMakeLists.txt or src/main.cpp)."),
                                 i18n("Create Starter C++ Setup"));
        return;
    }

    if (!QDir().mkpath(srcDirPath)) {
        KMessageBox::error(this, i18n("Could not create src directory:\n%1", srcDirPath), i18n("Create Starter C++ Setup"));
        return;
    }

    QFile cmakeFile(cmakePath);
    if (!cmakeFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create CMakeLists.txt."), i18n("Create Starter C++ Setup"));
        return;
    }
    cmakeFile.write(cppprojecttemplate::generateCMakeLists(targetName, targetName));
    cmakeFile.close();

    QFile mainCppFile(mainCppPath);
    if (!mainCppFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create src/main.cpp."), i18n("Create Starter C++ Setup"));
        return;
    }
    mainCppFile.write(cppprojecttemplate::generateMainCpp(true));
    mainCppFile.close();

    Q_EMIT fileOpenRequested(mainCppPath);
}

void FileSystemWidget::onNewUiDocument()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    const QStringList templates = {
        i18n("Blank Document"),
        i18n("HUD Bar (stat_chip + toast)"),
        i18n("Confirm Modal"),
        i18n("Dialog"),
    };
    bool ok = false;
    const QString choice = QInputDialog::getItem(this, i18n("New UI Document"), i18n("Starter template:"), templates, 0, false, &ok);
    if (!ok) {
        return;
    }

    QString name = QInputDialog::getText(this, i18n("New UI Document"), i18n("Document name:"), QLineEdit::Normal, QStringLiteral("ui.rml"), &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    if (QFileInfo(name).suffix().isEmpty()) {
        name += QStringLiteral(".rml");
    }

    const QString targetPath = QDir(selectedDirectory()).filePath(name);
    if (QFileInfo::exists(targetPath)) {
        KMessageBox::error(this, i18n("A file named '%1' already exists.", name), i18n("New UI Document"));
        return;
    }

    QByteArray content;
    const int idx = templates.indexOf(choice);
    if (idx == 1) {
        content = QByteArrayLiteral(
            "<rml>\n"
            "<head>\n"
            "    <link type=\"text/template\" href=\"?kaira/templates/stat_chip.rml\" />\n"
            "    <link type=\"text/template\" href=\"?kaira/templates/toast.rml\" />\n"
            "</head>\n"
            "<body>\n"
            "    <div data-model=\"hud\">\n"
            "        <div class=\"hbox\">\n"
            "            <template src=\"kaira-stat-chip\">\n"
            "                <span class=\"stat-label\">Score</span>\n"
            "                <span class=\"stat-value\">{{score}}</span>\n"
            "            </template>\n"
            "            <span class=\"spacer\"></span>\n"
            "            <span class=\"badge ok\">{{status}}</span>\n"
            "        </div>\n"
            "        <template src=\"kaira-toast\">{{message}}</template>\n"
            "    </div>\n"
            "</body>\n"
            "</rml>\n");
    } else if (idx == 2) {
        content = QByteArrayLiteral(
            "<rml>\n"
            "<head>\n"
            "    <link type=\"text/template\" href=\"?kaira/templates/confirm_modal.rml\" />\n"
            "</head>\n"
            "<body>\n"
            "    <div data-model=\"hud\">\n"
            "        <template src=\"kaira-confirm-modal\">\n"
            "            <h2>Confirm Action</h2>\n"
            "            <p class=\"muted\">Are you sure you want to continue?</p>\n"
            "            <div class=\"divider\"></div>\n"
            "            <div class=\"btn-row\">\n"
            "                <button data-event-click=\"cancel()\">Cancel</button>\n"
            "                <button class=\"primary\" data-event-click=\"confirm()\">Confirm</button>\n"
            "            </div>\n"
            "        </template>\n"
            "    </div>\n"
            "</body>\n"
            "</rml>\n");
    } else if (idx == 3) {
        content = QByteArrayLiteral(
            "<rml>\n"
            "<head>\n"
            "    <link type=\"text/template\" href=\"?kaira/templates/dialog.rml\" />\n"
            "</head>\n"
            "<body>\n"
            "    <template src=\"kaira-dialog\">\n"
            "        <h2>Dialog Title</h2>\n"
            "        <p class=\"muted\">Dialog content goes here.</p>\n"
            "    </template>\n"
            "</body>\n"
            "</rml>\n");
    } else {
        content = QByteArrayLiteral(
            "<rml>\n"
            "<head>\n"
            "</head>\n"
            "<body>\n"
            "    <div>Hello, Kaira UI</div>\n"
            "</body>\n"
            "</rml>\n");
    }

    QFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create '%1'.", name), i18n("New UI Document"));
        return;
    }
    file.write(content);
    file.close();

    Q_EMIT fileOpenRequested(targetPath);
}

void FileSystemWidget::onNewShader()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    bool ok = false;
    QString name =
        QInputDialog::getText(this, i18n("New Sprite Shader"), i18n("Shader name:"), QLineEdit::Normal, QStringLiteral("custom.frag"), &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    if (QFileInfo(name).suffix().isEmpty()) {
        name += QStringLiteral(".frag");
    }

    const QString targetPath = QDir(selectedDirectory()).filePath(name);
    if (QFileInfo::exists(targetPath)) {
        KMessageBox::error(this, i18n("A file named '%1' already exists.", name), i18n("New Sprite Shader"));
        return;
    }

    QFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create '%1'.", name), i18n("New Sprite Shader"));
        return;
    }

    const QByteArray starterShader = QByteArrayLiteral(
        "#version 450\n"
        "\n"
        "layout(location = 0) in vec2 fragUv;\n"
        "layout(location = 1) in vec4 fragColor;\n"
        "\n"
        "layout(set = 0, binding = 0) uniform sampler2D texSampler;\n"
        "\n"
        "layout(push_constant) uniform MaterialConstants\n"
        "{\n"
        "    layout(offset = 64) float uTime;\n"
        "    layout(offset = 68) float uPad0;\n"
        "    layout(offset = 72) float uPad1;\n"
        "    layout(offset = 76) float uPad2;\n"
        "    layout(offset = 80) vec4 uParams[3];\n"
        "} mat;\n"
        "\n"
        "layout(location = 0) out vec4 outColor;\n"
        "\n"
        "void main()\n"
        "{\n"
        "    vec4 tex = texture(texSampler, fragUv) * fragColor;\n"
        "    outColor = tex;\n"
        "}\n");
    file.write(starterShader);
    file.close();

    Q_EMIT fileOpenRequested(targetPath);
}

void FileSystemWidget::onCompileShader(const QString &sourcePath)
{
    compileShader(sourcePath, true);
}

void FileSystemWidget::compileShader(const QString &sourcePath, bool showMissingCompilerDialog)
{
    QString compiler = QStandardPaths::findExecutable(QStringLiteral("glslc"));
    bool isGlslc = !compiler.isEmpty();
    if (compiler.isEmpty()) {
        compiler = QStandardPaths::findExecutable(QStringLiteral("glslangValidator"));
    }
    if (compiler.isEmpty()) {
        const QString msg = i18n("Neither glslc nor glslangValidator was found on PATH.");
        Q_EMIT shaderCompileOutput(msg, true);
        if (showMissingCompilerDialog) {
            KMessageBox::error(this, msg, i18n("Compile Shader"));
        }
        return;
    }

    const QFileInfo info(sourcePath);
    const QString outPath = info.dir().filePath(info.completeBaseName() + QStringLiteral(".spv"));

    QStringList args;
    if (isGlslc) {
        args << sourcePath << QStringLiteral("-o") << outPath;
    } else {
        args << QStringLiteral("-V") << sourcePath << QStringLiteral("-o") << outPath;
    }

    QProcess proc;
    proc.start(compiler, args);
    if (!proc.waitForFinished(15000) || proc.exitCode() != 0) {
        const QString stdErr = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
        const QString detail = stdErr.isEmpty() ? i18n("Compiler exited with code %1.", proc.exitCode()) : stdErr;
        Q_EMIT shaderCompileOutput(i18n("Shader compile failed (%1):\n%2", info.fileName(), detail), true);
        return;
    }

    Q_EMIT shaderCompileOutput(i18n("Compiled shader %1 -> %2", info.fileName(), QFileInfo(outPath).fileName()), false);
    Q_EMIT shaderCompiled(outPath);
}

void FileSystemWidget::onNewUiStylesheet()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    bool ok = false;
    QString name =
        QInputDialog::getText(this, i18n("New UI Stylesheet"), i18n("Stylesheet name:"), QLineEdit::Normal, QStringLiteral("style.rcss"), &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    if (QFileInfo(name).suffix().isEmpty()) {
        name += QStringLiteral(".rcss");
    }

    const QString targetPath = QDir(selectedDirectory()).filePath(name);
    if (QFileInfo::exists(targetPath)) {
        KMessageBox::error(this, i18n("A file named '%1' already exists.", name), i18n("New UI Stylesheet"));
        return;
    }

    QFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create '%1'.", name), i18n("New UI Stylesheet"));
        return;
    }

    const QByteArray starterTemplate = QByteArrayLiteral(
        "/* Kaira RmlUi stylesheet */\n"
        "body {\n"
        "}\n");
    file.write(starterTemplate);
    file.close();

    Q_EMIT fileOpenRequested(targetPath);
}

void FileSystemWidget::onNewTemplateOverride()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    const auto builtins = kaira::runtime::builtinUiTemplates();
    QStringList items;
    items.reserve(static_cast<qsizetype>(builtins.size()));
    for (const auto &entry : builtins) {
        items.append(QString::fromUtf8(entry.overridePath.data(), static_cast<qsizetype>(entry.overridePath.size())));
    }

    bool ok = false;
    const QString selected = QInputDialog::getItem(this, i18n("New Template Override"), i18n("Built-in template:"), items, 0, false, &ok);
    if (!ok || selected.isEmpty()) {
        return;
    }

    const int idx = items.indexOf(selected);
    if (idx < 0 || static_cast<std::size_t>(idx) >= builtins.size()) {
        return;
    }

    const QString targetPath = QDir(m_rootPath).filePath(selected);
    if (QFileInfo::exists(targetPath)) {
        const auto choice = KMessageBox::questionTwoActions(this,
                                                            i18n("'%1' already exists. Open it instead?", selected),
                                                            i18n("Template Override Exists"),
                                                            KStandardGuiItem::open(),
                                                            KStandardGuiItem::cancel());
        if (choice == KMessageBox::PrimaryAction) {
            Q_EMIT fileOpenRequested(targetPath);
        }
        return;
    }

    const QString parentDir = QFileInfo(targetPath).absolutePath();
    if (!QDir().mkpath(parentDir)) {
        KMessageBox::error(this, i18n("Could not create directory '%1'.", parentDir), i18n("New Template Override"));
        return;
    }

    QFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KMessageBox::error(this, i18n("Failed to create '%1'.", selected), i18n("New Template Override"));
        return;
    }
    const auto &content = builtins[static_cast<std::size_t>(idx)].content;
    file.write(content.data(), static_cast<qint64>(content.size()));
    file.close();

    Q_EMIT fileOpenRequested(targetPath);
}

void FileSystemWidget::onImportAssets()
{
    if (m_rootPath.isEmpty()) {
        return;
    }

    const QStringList files = QFileDialog::getOpenFileNames(this, i18n("Import Assets"));
    if (files.isEmpty()) {
        return;
    }

    const QString targetDir = selectedDirectory();
    auto *jobManager = JobManager::instance();
    if (jobManager == nullptr) {
        return;
    }

    const QString label = i18np("Import %1 asset", "Import %1 assets", files.size());
    jobManager->enqueueTask(label, [files, targetDir]() -> QString {
        QStringList errors;
        for (const QString &srcPath : files) {
            const QFileInfo info(srcPath);
            const QString destPath = QDir(targetDir).filePath(info.fileName());
            if (QFileInfo::exists(destPath)) {
                errors.append(i18n("Skipped existing file: %1", info.fileName()));
                continue;
            }
            if (!QFile::copy(srcPath, destPath)) {
                errors.append(i18n("Failed to copy: %1", info.fileName()));
            }
        }
        return errors.join(QStringLiteral("\n"));
    });
}

void FileSystemWidget::onRenameSelected()
{
    const QModelIndex current = m_treeView->currentIndex();
    if (current.isValid()) {
        m_treeView->edit(current);
    }
}

void FileSystemWidget::onDeleteSelected()
{
    const QModelIndex current = m_treeView->currentIndex();
    const QString path = filePathForProxyIndex(current);
    if (path.isEmpty()) {
        return;
    }

    const QUrl targetUrl = QUrl::fromLocalFile(path);
    auto *job = new KIO::DeleteOrTrashJob({targetUrl}, KIO::AskUserActionInterface::Trash, KIO::AskUserActionInterface::DefaultConfirmation, this);
    job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, this));
    job->start();
}

void FileSystemWidget::onCopyRelativePath()
{
    const QString path = filePathForProxyIndex(m_treeView->currentIndex());
    if (path.isEmpty() || m_rootPath.isEmpty()) {
        return;
    }

    const QString relative = QDir(m_rootPath).relativeFilePath(path);
    QGuiApplication::clipboard()->setText(relative);
}

void FileSystemWidget::onRevealInFileManager()
{
    const QString path = filePathForProxyIndex(m_treeView->currentIndex());
    if (!path.isEmpty()) {
        KIO::highlightInFileManager({QUrl::fromLocalFile(path)});
        return;
    }
    if (!m_rootPath.isEmpty()) {
        KIO::highlightInFileManager({QUrl::fromLocalFile(m_rootPath)});
    }
}

QString FileSystemWidget::selectedDirectory() const
{
    const QString path = filePathForProxyIndex(m_treeView->currentIndex());
    if (path.isEmpty()) {
        return m_rootPath;
    }

    const QFileInfo info(path);
    return info.isDir() ? info.absoluteFilePath() : info.absolutePath();
}

QString FileSystemWidget::filePathForProxyIndex(const QModelIndex &proxyIndex) const
{
    if (!proxyIndex.isValid()) {
        return {};
    }
    const QModelIndex sourceIndex = m_proxyModel->mapToSource(proxyIndex);
    return m_model->filePath(sourceIndex);
}

void FileSystemWidget::updateEmptyState()
{
    const bool hasRoot = !m_rootPath.isEmpty();
    m_stack->setCurrentIndex(hasRoot ? 1 : 0);
    m_filterEdit->setEnabled(hasRoot);
    m_collapseButton->setEnabled(hasRoot);
    m_newButton->setEnabled(hasRoot);
    if (!hasRoot) {
        m_selectedFilePath.clear();
        m_metadataPanel->setVisible(false);
    }
}

void FileSystemWidget::updateMetadataPanel(const QString &filePath)
{
    const QFileInfo info(filePath);
    if (filePath.isEmpty() || !info.isFile()) {
        m_selectedFilePath.clear();
        m_metadataPanel->setVisible(false);
        return;
    }

    m_selectedFilePath = filePath;
    if (const auto meta = m_metadataProvider->metadataForFile(filePath)) {
        displayMetadata(filePath, *meta);
        return;
    }

    m_metadataLabel->setText(i18n("Loading metadata..."));
    m_metadataPanel->setVisible(true);
}

void FileSystemWidget::displayMetadata(const QString &filePath, const AssetMetadata &meta)
{
    QStringList lines;
    lines.append(QStringLiteral("<b>%1</b>").arg(QFileInfo(filePath).fileName().toHtmlEscaped()));
    if (!meta.typeName.isEmpty()) {
        lines.append(i18n("%1 (%2)", meta.typeName.toHtmlEscaped(), QLocale().formattedDataSize(meta.fileSizeBytes)));
    } else {
        lines.append(QLocale().formattedDataSize(meta.fileSizeBytes));
    }

    for (const auto &[name, value] : meta.properties) {
        lines.append(QStringLiteral("%1: %2").arg(name.toHtmlEscaped(), value.toHtmlEscaped()));
    }

    m_metadataLabel->setText(lines.join(QStringLiteral("<br/>")));
    m_metadataPanel->setVisible(true);
}
