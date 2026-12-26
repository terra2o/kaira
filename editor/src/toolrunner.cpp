// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "toolrunner.h"

#include "notifications.h"
#include "outputlogwidget.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QStandardPaths>

ToolRunner::ToolRunner(QWidget *parentWidget, OutputLogWidget *outputLog, QObject *parent)
    : QObject(parent)
    , m_parentWidget(parentWidget)
    , m_outputLog(outputLog)
{
}

QString ToolRunner::findTool(const QString &toolName)
{
    const QDir appDir(QCoreApplication::applicationDirPath());
    const QStringList candidates = {
        appDir.filePath(toolName),
        appDir.filePath(QStringLiteral("../tools/") + toolName),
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
                     const QString &successMessage)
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
    progress->setAutoClose(true);
    progress->setAutoReset(false);
    progress->setMinimumDuration(0);
    progress->show();

    connect(progress, &QProgressDialog::canceled, process, [process, this]() {
        if (process->state() != QProcess::NotRunning) {
            process->terminate();
            if (m_outputLog != nullptr) {
                m_outputLog->appendMessage(i18n("Cancelled tool process."), OutputLogWidget::LogLevel::Warning);
            }
        }
    });

    static const QRegularExpression progressRe(QStringLiteral("^\\[(\\d+)/(\\d+)\\]\\s*(.*)$"));
    auto *stdoutBuffer = new QString();

    connect(process, &QProcess::readyReadStandardOutput, this, [process, progress, stdoutBuffer, this]() {
        const QString chunk = QString::fromLocal8Bit(process->readAllStandardOutput());
        stdoutBuffer->append(chunk);

        while (true) {
            const int newlineIndex = stdoutBuffer->indexOf(QLatin1Char('\n'));
            if (newlineIndex < 0) {
                break;
            }
            const QString line = stdoutBuffer->left(newlineIndex).trimmed();
            stdoutBuffer->remove(0, newlineIndex + 1);

            if (line.isEmpty()) {
                continue;
            }

            const QRegularExpressionMatch match = progressRe.match(line);
            if (match.hasMatch()) {
                const int current = match.captured(1).toInt();
                const int total = match.captured(2).toInt();
                const QString label = match.captured(3);
                if (total > 0) {
                    progress->setMaximum(total);
                    progress->setValue(current);
                    progress->setLabelText(label);
                }
            }

            if (m_outputLog != nullptr) {
                m_outputLog->appendProcessOutput(line + QLatin1Char('\n'), false);
            }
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
            [process, progress, stdoutBuffer, toolName, successTitle, successMessage, this](int exitCode, QProcess::ExitStatus exitStatus) {
                if (!stdoutBuffer->trimmed().isEmpty() && m_outputLog != nullptr) {
                    m_outputLog->appendProcessOutput(*stdoutBuffer, false);
                }
                delete stdoutBuffer;

                progress->hide();
                progress->deleteLater();
                process->deleteLater();

                if (exitStatus == QProcess::NormalExit && exitCode == 0) {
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
            });

    if (m_outputLog != nullptr) {
        m_outputLog->appendMessage(i18n("Running %1 %2", toolName, arguments.join(QLatin1Char(' '))), OutputLogWidget::LogLevel::Info);
    }

    process->start(executable, arguments);
    if (!process->waitForStarted(3000)) {
        const QString msg = i18n("Failed to start %1: %2", toolName, process->errorString());
        progress->hide();
        progress->deleteLater();
        delete stdoutBuffer;
        process->deleteLater();
        if (m_outputLog != nullptr) {
            m_outputLog->appendMessage(msg, OutputLogWidget::LogLevel::Error);
        }
        notifications::notifyError(i18n("Tool Failed"), msg);
        return false;
    }

    return true;
}
