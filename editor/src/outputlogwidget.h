// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QWidget>

class QPlainTextEdit;
class QToolButton;

class OutputLogWidget : public QWidget
{
    Q_OBJECT

public:
    enum class LogLevel {
        Info,
        Warning,
        Error,
    };

    explicit OutputLogWidget(QWidget *parent = nullptr);

    void appendMessage(const QString &text, LogLevel level = LogLevel::Info);
    void appendProcessOutput(const QString &text, bool isError = false);

public Q_SLOTS:
    void clear();

private:
    void appendFormatted(const QString &text, LogLevel level, bool appendNewline);
    void scrollToBottomIfEnabled();

    QPlainTextEdit *m_textEdit = nullptr;
    QToolButton *m_autoScrollButton = nullptr;
};
