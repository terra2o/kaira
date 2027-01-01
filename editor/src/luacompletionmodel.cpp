// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "luacompletionmodel.h"

#include <KTextEditor/Document>
#include <KTextEditor/View>

#include <QIcon>
#include <QRegularExpression>

namespace
{

bool isIdentifierChar(QChar ch)
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_');
}

QString extractPrecedingIdentifier(const QString &line, int endCol)
{
    int start = endCol;
    while (start > 0 && isIdentifierChar(line.at(start - 1))) {
        --start;
    }
    return line.mid(start, endCol - start);
}

QIcon iconForKind(kaira::runtime::ScriptApiSymbolKind kind)
{
    switch (kind) {
    case kaira::runtime::ScriptApiSymbolKind::Function:
    case kaira::runtime::ScriptApiSymbolKind::Method:
    case kaira::runtime::ScriptApiSymbolKind::Callback:
        return QIcon::fromTheme(QStringLiteral("code-function"));
    case kaira::runtime::ScriptApiSymbolKind::Module:
        return QIcon::fromTheme(QStringLiteral("code-class"));
    case kaira::runtime::ScriptApiSymbolKind::EnumValue:
        return QIcon::fromTheme(QStringLiteral("code-context"));
    case kaira::runtime::ScriptApiSymbolKind::Variable:
        return QIcon::fromTheme(QStringLiteral("code-variable"));
    }
    return {};
}

KTextEditor::CodeCompletionModel::CompletionProperties completionPropertiesForKind(kaira::runtime::ScriptApiSymbolKind kind)
{
    switch (kind) {
    case kaira::runtime::ScriptApiSymbolKind::Function:
    case kaira::runtime::ScriptApiSymbolKind::Callback:
        return KTextEditor::CodeCompletionModel::Function | KTextEditor::CodeCompletionModel::GlobalScope;
    case kaira::runtime::ScriptApiSymbolKind::Method:
        return KTextEditor::CodeCompletionModel::Function | KTextEditor::CodeCompletionModel::Public;
    case kaira::runtime::ScriptApiSymbolKind::Module:
        return KTextEditor::CodeCompletionModel::Namespace | KTextEditor::CodeCompletionModel::GlobalScope;
    case kaira::runtime::ScriptApiSymbolKind::EnumValue:
        return KTextEditor::CodeCompletionModel::Enum | KTextEditor::CodeCompletionModel::Const;
    case kaira::runtime::ScriptApiSymbolKind::Variable:
        return KTextEditor::CodeCompletionModel::Variable | KTextEditor::CodeCompletionModel::LocalScope;
    }
    return KTextEditor::CodeCompletionModel::NoProperty;
}

QString resolveMethodReceiverType(KTextEditor::Document *doc, int cursorLine, const QString &receiver)
{
    if (receiver == QStringLiteral("entity")) {
        return QStringLiteral("Entity");
    }
    if (doc == nullptr || receiver.isEmpty()) {
        return {};
    }

    const QRegularExpression tweenAssign(QStringLiteral(R"(\b(?:local\s+)?%1\s*=\s*tween\.create\s*\()").arg(QRegularExpression::escape(receiver)));
    const QRegularExpression entityAssign(
        QStringLiteral(R"(\b(?:local\s+)?%1\s*=\s*scene\.(?:findEntity(?:ByName)?|createEntity|spawn)\s*\()").arg(QRegularExpression::escape(receiver)));

    const int firstLine = qMax(0, cursorLine - 200);
    for (int lineIdx = cursorLine; lineIdx >= firstLine; --lineIdx) {
        const QString text = doc->line(lineIdx);
        if (tweenAssign.match(text).hasMatch()) {
            return QStringLiteral("Tween");
        }
        if (entityAssign.match(text).hasMatch()) {
            return QStringLiteral("Entity");
        }
    }
    return {};
}

QString toQString(std::string_view view)
{
    return QString::fromUtf8(view.data(), static_cast<qsizetype>(view.size()));
}

} // namespace

LuaCompletionModel::LuaCompletionModel(QObject *parent)
    : KTextEditor::CodeCompletionModel(parent)
{
}

LuaCompletionModel::~LuaCompletionModel() = default;

void LuaCompletionModel::completionInvoked(KTextEditor::View *view, const KTextEditor::Range &range, InvocationType /*invocationType*/)
{
    beginResetModel();
    m_items.clear();

    if (view == nullptr || view->document() == nullptr) {
        endResetModel();
        return;
    }

    KTextEditor::Document *doc = view->document();
    const QString line = doc->line(range.start().line());
    const int col = qBound(0, range.start().column(), line.size());

    const auto allSymbols = kaira::runtime::scriptApiSymbols();

    if (col > 0 && line.at(col - 1) == QLatin1Char('.')) {
        const QString receiver = extractPrecedingIdentifier(line, col - 1);
        const QByteArray receiverUtf8 = receiver.toUtf8();
        const std::string_view scope(receiverUtf8.constData(), static_cast<std::size_t>(receiverUtf8.size()));
        for (const auto &sym : allSymbols) {
            if (!scope.empty() && sym.scope == scope) {
                m_items.push_back(sym);
            }
        }
    } else if (col > 0 && line.at(col - 1) == QLatin1Char(':')) {
        const QString receiver = extractPrecedingIdentifier(line, col - 1);
        const QString resolvedType = resolveMethodReceiverType(doc, range.start().line(), receiver);
        const QByteArray resolvedUtf8 = resolvedType.toUtf8();
        const std::string_view resolvedScope(resolvedUtf8.constData(), static_cast<std::size_t>(resolvedUtf8.size()));
        for (const auto &sym : allSymbols) {
            if (resolvedScope.empty()) {
                if (sym.scope == "Entity" || sym.scope == "Tween") {
                    m_items.push_back(sym);
                }
            } else if (sym.scope == resolvedScope) {
                m_items.push_back(sym);
            }
        }
    } else {
        for (const auto &sym : allSymbols) {
            if (sym.scope.empty()) {
                m_items.push_back(sym);
            }
        }
    }

    setRowCount(static_cast<int>(m_items.size()));
    endResetModel();
}

void LuaCompletionModel::executeCompletionItem(KTextEditor::View *view, const KTextEditor::Range &word, const QModelIndex &index) const
{
    if (view == nullptr || view->document() == nullptr || !index.isValid()) {
        return;
    }
    const int row = index.row();
    if (row < 0 || row >= static_cast<int>(m_items.size())) {
        return;
    }

    const QString text = toQString(m_items[static_cast<std::size_t>(row)].name);
    view->document()->replaceText(word, text);
}

QVariant LuaCompletionModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        return {};
    }
    const int row = index.row();
    if (row < 0 || row >= static_cast<int>(m_items.size())) {
        return {};
    }

    const auto &sym = m_items[static_cast<std::size_t>(row)];

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case Prefix:
            return toQString(sym.returnType);
        case Name:
            return toQString(sym.name);
        case Postfix:
            return toQString(sym.signature);
        default:
            return {};
        }
    }

    if (role == Qt::DecorationRole && index.column() == Icon) {
        return iconForKind(sym.kind);
    }

    if (role == Qt::ToolTipRole) {
        return toQString(sym.doc);
    }

    if (role == CompletionRole) {
        return QVariant::fromValue(completionPropertiesForKind(sym.kind));
    }

    if (role == IsExpandable) {
        return false;
    }

    if (role == MatchQuality) {
        return 10;
    }

    return {};
}

bool LuaCompletionModel::shouldStartCompletion(KTextEditor::View *view, const QString &insertedText, bool userInsertion, const KTextEditor::Cursor &position)
{
    if (userInsertion && !insertedText.isEmpty()) {
        const QChar last = insertedText.back();
        if (last == QLatin1Char('.') || last == QLatin1Char(':')) {
            return true;
        }
    }
    return CodeCompletionModelControllerInterface::shouldStartCompletion(view, insertedText, userInsertion, position);
}

KTextEditor::Range LuaCompletionModel::completionRange(KTextEditor::View *view, const KTextEditor::Cursor &position)
{
    if (view == nullptr || view->document() == nullptr) {
        return KTextEditor::Range(position, position);
    }
    const QString line = view->document()->line(position.line());
    const int endCol = qBound(0, position.column(), line.size());
    int startCol = endCol;
    while (startCol > 0 && isIdentifierChar(line.at(startCol - 1))) {
        --startCol;
    }
    return KTextEditor::Range(position.line(), startCol, position.line(), endCol);
}

bool LuaCompletionModel::shouldAbortCompletion(KTextEditor::View * /*view*/, const KTextEditor::Range & /*range*/, const QString &currentCompletion)
{
    for (const QChar ch : currentCompletion) {
        if (!isIdentifierChar(ch)) {
            return true;
        }
    }
    return false;
}

bool LuaCompletionModel::shouldHideItemsWithEqualNames() const
{
    return false;
}
