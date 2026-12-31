// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "scripteditorwidget.h"

#include "luacompletionmodel.h"

#include <KLocalizedString>
#include <KMessageBox>
#include <KTextEditor/Document>
#include <KTextEditor/Editor>
#include <KTextEditor/View>

#include <QFileInfo>
#include <QLabel>
#include <QStackedWidget>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

ScriptEditorWidget::ScriptEditorWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_stack = new QStackedWidget(this);

    auto *emptyLabel = new QLabel(i18n("No files open.\nDouble-click a script, shader, or text file in FileSystem to edit it."), this);
    emptyLabel->setAlignment(Qt::AlignCenter);
    emptyLabel->setWordWrap(true);
    m_stack->addWidget(emptyLabel);

    m_tabWidget = new QTabWidget(this);
    m_tabWidget->setTabsClosable(true);
    m_tabWidget->setMovable(true);
    m_tabWidget->setDocumentMode(true);
    m_stack->addWidget(m_tabWidget);

    layout->addWidget(m_stack);

    m_luaCompletionModel = new LuaCompletionModel(this);

    connect(m_tabWidget, &QTabWidget::currentChanged, this, &ScriptEditorWidget::onCurrentTabChanged);
    connect(m_tabWidget, &QTabWidget::tabCloseRequested, this, &ScriptEditorWidget::onTabCloseRequested);

    updateEmptyState();
}

ScriptEditorWidget::~ScriptEditorWidget() = default;

bool ScriptEditorWidget::openFile(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        return false;
    }

    const QString canonicalPath = info.canonicalFilePath().isEmpty() ? info.absoluteFilePath() : info.canonicalFilePath();
    const int existingIndex = findTabIndexByPath(canonicalPath);
    if (existingIndex >= 0) {
        m_tabWidget->setCurrentIndex(existingIndex);
        updateEmptyState();
        return true;
    }

    auto *editor = KTextEditor::Editor::instance();
    if (editor == nullptr) {
        return false;
    }

    KTextEditor::Document *doc = editor->createDocument(this);
    if (doc == nullptr) {
        return false;
    }

    if (!doc->openUrl(QUrl::fromLocalFile(canonicalPath))) {
        doc->deleteLater();
        return false;
    }

    applyFallbackHighlighting(doc, canonicalPath);

    KTextEditor::View *view = doc->createView(m_tabWidget);
    if (view == nullptr) {
        doc->deleteLater();
        return false;
    }

    if (info.suffix().compare(QStringLiteral("lua"), Qt::CaseInsensitive) == 0 && m_luaCompletionModel != nullptr) {
        view->registerCompletionModel(m_luaCompletionModel);
    }

    m_entries.insert(view, TabEntry{doc, view, canonicalPath});
    const int tabIndex = m_tabWidget->addTab(view, info.fileName());
    m_tabWidget->setTabToolTip(tabIndex, canonicalPath);
    m_tabWidget->setCurrentIndex(tabIndex);

    connect(doc, &KTextEditor::Document::modifiedChanged, this, [this, view](KTextEditor::Document *) {
        const int idx = m_tabWidget->indexOf(view);
        if (idx >= 0) {
            updateTabTitle(idx);
        }
        Q_EMIT modifiedStateChanged(hasModifiedFiles());
    });
    connect(doc, &KTextEditor::Document::documentSavedOrUploaded, this, [this, canonicalPath](KTextEditor::Document *, bool) {
        Q_EMIT fileSaved(canonicalPath);
    });

    updateEmptyState();
    return true;
}

bool ScriptEditorWidget::saveCurrentFile()
{
    QWidget *current = m_tabWidget->currentWidget();
    TabEntry *entry = entryForWidget(current);
    if (entry == nullptr || entry->document == nullptr) {
        return false;
    }

    return entry->document->save();
}

bool ScriptEditorWidget::saveAllModified()
{
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (it.value().document != nullptr && it.value().document->isModified()) {
            if (!it.value().document->save()) {
                return false;
            }
        }
    }
    return true;
}

bool ScriptEditorWidget::hasModifiedFiles() const
{
    for (auto it = m_entries.constBegin(); it != m_entries.constEnd(); ++it) {
        if (it.value().document != nullptr && it.value().document->isModified()) {
            return true;
        }
    }
    return false;
}

QString ScriptEditorWidget::currentFilePath() const
{
    const TabEntry *entry = entryForWidget(m_tabWidget->currentWidget());
    return entry != nullptr ? entry->canonicalPath : QString();
}

bool ScriptEditorWidget::closeTab(int index)
{
    QWidget *widget = m_tabWidget->widget(index);
    TabEntry *entry = entryForWidget(widget);
    if (entry == nullptr) {
        return true;
    }

    if (entry->document != nullptr && entry->document->isModified()) {
        const QString fileName = QFileInfo(entry->canonicalPath).fileName();
        const int choice = KMessageBox::warningTwoActionsCancel(this,
                                                                i18n("The file \"%1\" has unsaved changes. Do you want to save them before closing?", fileName),
                                                                i18n("Unsaved Changes"),
                                                                KStandardGuiItem::save(),
                                                                KStandardGuiItem::discard());
        if (choice == KMessageBox::Cancel) {
            return false;
        }
        if (choice == KMessageBox::PrimaryAction) {
            if (!entry->document->save()) {
                return false;
            }
        }
    }

    KTextEditor::Document *doc = entry->document;
    m_entries.remove(widget);
    m_tabWidget->removeTab(index);
    widget->deleteLater();
    if (doc != nullptr) {
        doc->deleteLater();
    }

    updateEmptyState();
    Q_EMIT modifiedStateChanged(hasModifiedFiles());
    return true;
}

bool ScriptEditorWidget::closeAllTabs()
{
    while (m_tabWidget->count() > 0) {
        if (!closeTab(0)) {
            return false;
        }
    }
    return true;
}

void ScriptEditorWidget::onCurrentTabChanged(int index)
{
    QWidget *widget = m_tabWidget->widget(index);
    const TabEntry *entry = entryForWidget(widget);
    Q_EMIT currentFileChanged(entry != nullptr ? entry->canonicalPath : QString());
}

void ScriptEditorWidget::onTabCloseRequested(int index)
{
    closeTab(index);
}

void ScriptEditorWidget::updateEmptyState()
{
    m_stack->setCurrentIndex(m_tabWidget->count() > 0 ? 1 : 0);
}

void ScriptEditorWidget::updateTabTitle(int index)
{
    const TabEntry *entry = entryForWidget(m_tabWidget->widget(index));
    if (entry == nullptr || entry->document == nullptr) {
        return;
    }

    QString title = QFileInfo(entry->canonicalPath).fileName();
    if (entry->document->isModified()) {
        title.append(QLatin1Char('*'));
    }
    m_tabWidget->setTabText(index, title);
}

int ScriptEditorWidget::findTabIndexByPath(const QString &canonicalPath) const
{
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        const TabEntry *entry = entryForWidget(m_tabWidget->widget(i));
        if (entry != nullptr && entry->canonicalPath == canonicalPath) {
            return i;
        }
    }
    return -1;
}

ScriptEditorWidget::TabEntry *ScriptEditorWidget::entryForWidget(QWidget *widget)
{
    if (widget == nullptr) {
        return nullptr;
    }
    auto it = m_entries.find(widget);
    return it != m_entries.end() ? &it.value() : nullptr;
}

const ScriptEditorWidget::TabEntry *ScriptEditorWidget::entryForWidget(QWidget *widget) const
{
    if (widget == nullptr) {
        return nullptr;
    }
    auto it = m_entries.constFind(widget);
    return it != m_entries.constEnd() ? &it.value() : nullptr;
}

void ScriptEditorWidget::applyFallbackHighlighting(KTextEditor::Document *doc, const QString &path)
{
    if (doc == nullptr) {
        return;
    }

    const QString mode = doc->highlightingMode();
    if (!mode.isEmpty() && mode != QStringLiteral("Normal") && mode != QStringLiteral("None")) {
        return;
    }

    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    if (info.fileName().compare(QStringLiteral("CMakeLists.txt"), Qt::CaseInsensitive) == 0 || suffix == QStringLiteral("cmake")) {
        doc->setHighlightingMode(QStringLiteral("CMake"));
    } else if (suffix == QStringLiteral("cpp") || suffix == QStringLiteral("cc") || suffix == QStringLiteral("cxx") || suffix == QStringLiteral("hpp")
               || suffix == QStringLiteral("hxx") || suffix == QStringLiteral("hh") || suffix == QStringLiteral("h")) {
        doc->setHighlightingMode(QStringLiteral("C++"));
    } else if (suffix == QStringLiteral("kscene") || suffix == QStringLiteral("kaira")) {
        doc->setHighlightingMode(QStringLiteral("JSON"));
    } else if (suffix == QStringLiteral("rml")) {
        doc->setHighlightingMode(QStringLiteral("XML"));
    } else if (suffix == QStringLiteral("rcss")) {
        doc->setHighlightingMode(QStringLiteral("CSS"));
    }
}
