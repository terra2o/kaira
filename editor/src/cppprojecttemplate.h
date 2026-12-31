// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QString>

namespace cppprojecttemplate
{

QByteArray generateCMakeLists(const QString &projectName, const QString &targetName);
QByteArray generateMainCpp(bool enableLua);
QByteArray generateHeader(const QString &className);
QByteArray generateSource(const QString &className, const QString &headerFileName);

} // namespace cppprojecttemplate
