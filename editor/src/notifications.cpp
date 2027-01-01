// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "notifications.h"

#include <KNotification>

namespace notifications
{

void sendEvent(const QString &eventId, const QString &title, const QString &text, const QString &iconName)
{
    auto *notification = new KNotification(eventId);
    notification->setTitle(title);
    notification->setText(text);
    if (!iconName.isEmpty()) {
        notification->setIconName(iconName);
    }
    notification->sendEvent();
}

void notifyRunnerFinished(const QString &title, const QString &text)
{
    sendEvent(QStringLiteral("runnerFinished"), title, text, QStringLiteral("media-playback-stop"));
}

void notifyRunnerError(const QString &title, const QString &text)
{
    sendEvent(QStringLiteral("runnerError"), title, text, QStringLiteral("dialog-error"));
}

void notifyBuildFinished(const QString &title, const QString &text)
{
    sendEvent(QStringLiteral("buildFinished"), title, text, QStringLiteral("dialog-ok-apply"));
}

void notifyExportFinished(const QString &title, const QString &text)
{
    sendEvent(QStringLiteral("exportFinished"), title, text, QStringLiteral("document-export"));
}

void notifyUpdateAvailable(const QString &title, const QString &text)
{
    sendEvent(QStringLiteral("updateAvailable"), title, text, QStringLiteral("system-software-update"));
}

void notifyError(const QString &title, const QString &text)
{
    sendEvent(QStringLiteral("editorError"), title, text, QStringLiteral("dialog-error"));
}

} // namespace notifications
