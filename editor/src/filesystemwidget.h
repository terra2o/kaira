// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QWidget>

class AssetMetadataProvider;
class QAction;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QModelIndex;
class QPoint;
class QSortFilterProxyModel;
class QStackedWidget;
class QToolButton;
class QTreeView;
class ThumbnailProvider;
struct AssetMetadata;

class FileSystemWidget : public QWidget
{
    Q_OBJECT

public:
    explicit FileSystemWidget(QWidget *parent = nullptr);

    void setRootPath(const QString &path);
    void clearRootPath();
    void setCppEnabled(bool enabled);
    void compileShader(const QString &sourcePath, bool showMissingCompilerDialog = true);

Q_SIGNALS:
    void sceneOpenRequested(const QString &path);
    void fileOpenRequested(const QString &path);
    void uiDocumentPreviewRequested(const QString &path);
    void fontPreviewRequested(const QString &path);
    void shaderCompileOutput(const QString &message, bool isError);
    void shaderCompiled(const QString &spvPath);

private Q_SLOTS:
    void onFilterChanged(const QString &text);
    void onDoubleClicked(const QModelIndex &proxyIndex);
    void onContextMenuRequested(const QPoint &pos);
    void onNewFolder();
    void onNewScene();
    void onNewScript();
    void onNewCppModule();
    void onCreateCppStarter();
    void onNewShader();
    void onNewUiDocument();
    void onNewUiStylesheet();
    void onNewTemplateOverride();
    void onImportAssets();
    void onRenameSelected();
    void onDeleteSelected();
    void onCopyRelativePath();
    void onRevealInFileManager();
    void onCompileShader(const QString &sourcePath);

private:
    QString selectedDirectory() const;
    QString filePathForProxyIndex(const QModelIndex &proxyIndex) const;
    void updateEmptyState();
    void updateMetadataPanel(const QString &filePath);
    void displayMetadata(const QString &filePath, const AssetMetadata &meta);

    QString m_rootPath;
    QString m_selectedFilePath;
    bool m_cppEnabled = false;

    QAction *m_newCppModuleAction = nullptr;
    QAction *m_createCppStarterAction = nullptr;

    QLineEdit *m_filterEdit = nullptr;
    QToolButton *m_collapseButton = nullptr;
    QToolButton *m_newButton = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTreeView *m_treeView = nullptr;
    QWidget *m_metadataPanel = nullptr;
    QLabel *m_metadataLabel = nullptr;
    QFileSystemModel *m_model = nullptr;
    QSortFilterProxyModel *m_proxyModel = nullptr;
    ThumbnailProvider *m_thumbnails = nullptr;
    AssetMetadataProvider *m_metadataProvider = nullptr;
};
