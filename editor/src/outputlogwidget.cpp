// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "outputlogwidget.h"

#include <KLocalizedString>

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QIcon>
#include <QPalette>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>

OutputLogWidget::OutputLogWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    auto *toolbarLayout = new QHBoxLayout();
    toolbarLayout->setContentsMargins(2, 2, 2, 0);
    toolbarLayout->setSpacing(2);

    auto *clearButton = new QToolButton(this);
    clearButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear")));
    clearButton->setText(i18n("Clear"));
    clearButton->setToolTip(i18n("Clear output log"));
    clearButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    clearButton->setAutoRaise(true);
    connect(clearButton, &QToolButton::clicked, this, &OutputLogWidget::clear);

    m_autoScrollButton = new QToolButton(this);
    m_autoScrollButton->setIcon(QIcon::fromTheme(QStringLiteral("go-down")));
    m_autoScrollButton->setText(i18n("Auto-scroll"));
    m_autoScrollButton->setToolTip(i18n("Automatically scroll to new output"));
    m_autoScrollButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_autoScrollButton->setCheckable(true);
    m_autoScrollButton->setChecked(true);
    m_autoScrollButton->setAutoRaise(true);

    toolbarLayout->addWidget(clearButton);
    toolbarLayout->addWidget(m_autoScrollButton);
    toolbarLayout->addStretch();

    m_textEdit = new QPlainTextEdit(this);
    m_textEdit->setReadOnly(true);
    m_textEdit->setMaximumBlockCount(5000);
    m_textEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_textEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_textEdit->setPlaceholderText(i18n("Runtime and build output will appear here."));

    layout->addLayout(toolbarLayout);
    layout->addWidget(m_textEdit);
}

void OutputLogWidget::appendMessage(const QString &text, LogLevel level)
{
    appendFormatted(text, level, true);
}

void OutputLogWidget::appendProcessOutput(const QString &text, bool isError)
{
    if (text.isEmpty()) {
        return;
    }
    appendFormatted(text, isError ? LogLevel::Error : LogLevel::Info, false);
}

void OutputLogWidget::clear()
{
    m_textEdit->clear();
}

void OutputLogWidget::appendFormatted(const QString &text, LogLevel level, bool appendNewline)
{
    QTextCharFormat format;
    const QPalette pal = m_textEdit->palette();
    switch (level) {
    case LogLevel::Error:
        format.setForeground(QColor(0xd9, 0x38, 0x38));
        break;
    case LogLevel::Warning:
        format.setForeground(QColor(0xc9, 0x8a, 0x16));
        break;
    case LogLevel::Info:
        format.setForeground(pal.color(QPalette::Text));
        break;
    }

    QTextCursor cursor = m_textEdit->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(appendNewline ? (text + QLatin1Char('\n')) : text, format);
    scrollToBottomIfEnabled();
}

void OutputLogWidget::scrollToBottomIfEnabled()
{
    if (!m_autoScrollButton->isChecked()) {
        return;
    }
    QScrollBar *scrollBar = m_textEdit->verticalScrollBar();
    scrollBar->setValue(scrollBar->maximum());
}
