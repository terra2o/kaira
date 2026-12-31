// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

class OutputLogWidget;
class QWidget;

class ToolRunner : public QObject
{
    Q_OBJECT

public:
    explicit ToolRunner(QWidget *parentWidget, OutputLogWidget *outputLog, QObject *parent = nullptr);

    /// locates a kaira cli tool next to the editor executable, in a sibling build directory, or on PATH.
    static QString findTool(const QString &toolName);

    /// runs a cli tool asynchronously with a progress dialog and streams output to OutputLogWidget.
    bool run(const QString &toolName,
             const QStringList &arguments,
             const QString &dialogTitle,
             const QString &successTitle,
             const QString &successMessage,
             std::function<void(bool success)> onFinished = {});

private:
    QWidget *m_parentWidget = nullptr;
    OutputLogWidget *m_outputLog = nullptr;
};
