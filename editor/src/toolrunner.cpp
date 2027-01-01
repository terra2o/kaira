// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "toolrunner.h"

#include "notifications.h"
#include "outputlogwidget.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QStandardPaths>

#include <memory>

ToolRunner::ToolRunner(QWidget *parentWidget, OutputLogWidget *outputLog, QObject *parent)
    : QObject(parent)
    , m_parentWidget(parentWidget)
    , m_outputLog(outputLog)
{
}

QString ToolRunner::findTool(const QString &toolName)
{
    QString exeName = toolName;
#ifdef Q_OS_WIN
    if (!exeName.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
        exeName += QStringLiteral(".exe");
    }
#endif
    const QDir appDir(QCoreApplication::applicationDirPath());
    const QStringList candidates = {
        appDir.filePath(exeName),
        appDir.filePath(QStringLiteral("../tools/") + exeName),
    };

    for (const QString &candidate : candidates) {
        const QFileInfo info(candidate);
        if (info.exists() && info.isExecutable()) {
            return info.absoluteFilePath();
        }
    }

    return QStandardPaths::findExecutable(toolName);
}

bool ToolRunner::run(const QString &toolName,
                     const QStringList &arguments,
                     const QString &dialogTitle,
                     const QString &successTitle,
                     const QString &successMessage,
                     std::function<void(bool success)> onFinished)
{
    const QString executable = findTool(toolName);
    if (executable.isEmpty()) {
        const QString error = i18n("Could not find CLI tool: %1", toolName);
        if (m_outputLog != nullptr) {
            m_outputLog->appendMessage(error, OutputLogWidget::LogLevel::Error);
        }
        notifications::notifyError(i18n("Tool Not Found"), error);
        return false;
    }

    auto *process = new QProcess(this);
    auto *progress = new QProgressDialog(dialogTitle, i18n("Cancel"), 0, 0, m_parentWidget);
    progress->setWindowTitle(dialogTitle);
    progress->setWindowModality(Qt::WindowModal);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setMinimumDuration(0);
    progress->show();

    const QPointer<QProgressDialog> progressPtr(progress);

    connect(progress, &QProgressDialog::canceled, process, [process, this]() {
        if (process->state() != QProcess::NotRunning) {
            process->terminate();
            if (m_outputLog != nullptr) {
                m_outputLog->appendMessage(i18n("Cancelled tool process."), OutputLogWidget::LogLevel::Warning);
            }
        }
    });

    static const QRegularExpression progressRe(QStringLiteral("^\\[(\\d+)/(\\d+)\\]\\s*(.*)$"));
    auto stdoutBuffer = std::make_shared<QString>();

    connect(process, &QProcess::readyReadStandardOutput, this, [process, progressPtr, stdoutBuffer, this]() {
        const QString chunk = QString::fromLocal8Bit(process->readAllStandardOutput());
        stdoutBuffer->append(chunk);

        // drain complete lines before updating QProgressDialog, which may process events re-entrantly
        QStringList lines;
        while (true) {
            const int newlineIndex = stdoutBuffer->indexOf(QLatin1Char('\n'));
            if (newlineIndex < 0) {
                break;
            }
            const QString line = stdoutBuffer->left(newlineIndex).trimmed();
            stdoutBuffer->remove(0, newlineIndex + 1);
            if (!line.isEmpty()) {
                lines.append(line);
            }
        }

        int lastCurrent = -1;
        int lastTotal = 0;
        QString lastLabel;

        for (const QString &line : lines) {
            const QRegularExpressionMatch match = progressRe.match(line);
            if (match.hasMatch()) {
                const int total = match.captured(2).toInt();
                if (total > 0) {
                    lastCurrent = match.captured(1).toInt();
                    lastTotal = total;
                    lastLabel = match.captured(3);
                }
            }

            if (m_outputLog != nullptr) {
                m_outputLog->appendProcessOutput(line + QLatin1Char('\n'), false);
            }
        }

        if (progressPtr && lastTotal > 0) {
            progressPtr->setMaximum(lastTotal);
            progressPtr->setLabelText(lastLabel);
            progressPtr->setValue(lastCurrent);
        }
    });

    connect(process, &QProcess::readyReadStandardError, this, [process, this]() {
        const QString errText = QString::fromLocal8Bit(process->readAllStandardError());
        if (m_outputLog != nullptr && !errText.isEmpty()) {
            m_outputLog->appendProcessOutput(errText, true);
        }
    });

    connect(process,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this,
            [process, progressPtr, stdoutBuffer, toolName, successTitle, successMessage, onFinished, this](int exitCode, QProcess::ExitStatus exitStatus) {
                if (!stdoutBuffer->trimmed().isEmpty() && m_outputLog != nullptr) {
                    m_outputLog->appendProcessOutput(*stdoutBuffer, false);
                }
                stdoutBuffer->clear();

                if (progressPtr) {
                    progressPtr->hide();
                    progressPtr->deleteLater();
                }
                process->deleteLater();

                const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
                if (ok) {
                    if (m_outputLog != nullptr) {
                        m_outputLog->appendMessage(successMessage, OutputLogWidget::LogLevel::Info);
                    }
                    notifications::notifyBuildFinished(successTitle, successMessage);
                } else if (exitStatus == QProcess::CrashExit) {
                    const QString msg = i18n("%1 terminated unexpectedly.", toolName);
                    if (m_outputLog != nullptr) {
                        m_outputLog->appendMessage(msg, OutputLogWidget::LogLevel::Error);
                    }
                    notifications::notifyError(i18n("Tool Failed"), msg);
                } else {
                    const QString msg = i18n("%1 exited with code %2.", toolName, exitCode);
                    if (m_outputLog != nullptr) {
                        m_outputLog->appendMessage(msg, OutputLogWidget::LogLevel::Error);
                    }
                    notifications::notifyError(i18n("Tool Failed"), msg);
                }

                if (onFinished) {
                    onFinished(ok);
                }
            });

    if (m_outputLog != nullptr) {
        m_outputLog->appendMessage(i18n("Running %1 %2", toolName, arguments.join(QLatin1Char(' '))), OutputLogWidget::LogLevel::Info);
    }

    process->start(executable, arguments);
    if (!process->waitForStarted(3000)) {
        const QString msg = i18n("Failed to start %1: %2", toolName, process->errorString());
        if (progressPtr) {
            progressPtr->hide();
            progressPtr->deleteLater();
        }
        process->deleteLater();
        if (m_outputLog != nullptr) {
            m_outputLog->appendMessage(msg, OutputLogWidget::LogLevel::Error);
        }
        notifications::notifyError(i18n("Tool Failed"), msg);
        return false;
    }

    return true;
}
