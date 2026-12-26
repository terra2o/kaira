// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QWidget>

class QFileSystemModel;
class QLineEdit;
class QModelIndex;
class QPoint;
class QSortFilterProxyModel;
class QStackedWidget;
class QToolButton;
class QTreeView;
class ThumbnailProvider;

class FileSystemWidget : public QWidget
{
    Q_OBJECT

public:
    explicit FileSystemWidget(QWidget *parent = nullptr);

    void setRootPath(const QString &path);
    void clearRootPath();

Q_SIGNALS:
    void sceneOpenRequested(const QString &path);
    void fileOpenRequested(const QString &path);

private Q_SLOTS:
    void onFilterChanged(const QString &text);
    void onDoubleClicked(const QModelIndex &proxyIndex);
    void onContextMenuRequested(const QPoint &pos);
    void onNewFolder();
    void onNewScene();
    void onImportAssets();
    void onRenameSelected();
    void onDeleteSelected();
    void onCopyRelativePath();
    void onRevealInFileManager();

private:
    QString selectedDirectory() const;
    QString filePathForProxyIndex(const QModelIndex &proxyIndex) const;
    void updateEmptyState();

    QString m_rootPath;

    QLineEdit *m_filterEdit = nullptr;
    QToolButton *m_collapseButton = nullptr;
    QToolButton *m_newButton = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTreeView *m_treeView = nullptr;
    QFileSystemModel *m_model = nullptr;
    QSortFilterProxyModel *m_proxyModel = nullptr;
    ThumbnailProvider *m_thumbnails = nullptr;
};
