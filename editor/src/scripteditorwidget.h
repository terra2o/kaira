// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QHash>
#include <QString>
#include <QWidget>

class LuaCompletionModel;
class QStackedWidget;
class QTabWidget;

namespace KTextEditor
{
class Document;
class View;
}

class ScriptEditorWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ScriptEditorWidget(QWidget *parent = nullptr);
    ~ScriptEditorWidget() override;

    bool openFile(const QString &path);
    bool saveCurrentFile();
    bool saveAllModified();
    bool hasModifiedFiles() const;
    QString currentFilePath() const;
    bool closeTab(int index);
    bool closeAllTabs();

Q_SIGNALS:
    void currentFileChanged(const QString &path);
    void modifiedStateChanged(bool hasModified);
    void fileSaved(const QString &path);

private Q_SLOTS:
    void onCurrentTabChanged(int index);
    void onTabCloseRequested(int index);

private:
    struct TabEntry {
        KTextEditor::Document *document = nullptr;
        KTextEditor::View *view = nullptr;
        QString canonicalPath;
    };

    void updateEmptyState();
    void updateTabTitle(int index);
    int findTabIndexByPath(const QString &canonicalPath) const;
    TabEntry *entryForWidget(QWidget *widget);
    const TabEntry *entryForWidget(QWidget *widget) const;
    void applyFallbackHighlighting(KTextEditor::Document *doc, const QString &path);

    QStackedWidget *m_stack = nullptr;
    QTabWidget *m_tabWidget = nullptr;
    LuaCompletionModel *m_luaCompletionModel = nullptr;
    QHash<QWidget *, TabEntry> m_entries;
};
