// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

namespace notifications
{

void sendEvent(const QString &eventId, const QString &title, const QString &text, const QString &iconName = {});

void notifyRunnerFinished(const QString &title, const QString &text);
void notifyRunnerError(const QString &title, const QString &text);
void notifyBuildFinished(const QString &title, const QString &text);
void notifyExportFinished(const QString &title, const QString &text);
void notifyUpdateAvailable(const QString &title, const QString &text);
void notifyError(const QString &title, const QString &text);

} // namespace notifications
