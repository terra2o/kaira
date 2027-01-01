// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <KAboutData>
#include <KCrash>
#include <KIconTheme>
#include <KLocalizedString>

#include <QApplication>

#include "kaira/shared/version.hpp"
#include "mainwindow.h"

int main(int argc, char *argv[])
{
    KIconTheme::initTheme();

    QApplication app(argc, argv);

    KLocalizedString::setApplicationDomain(QByteArrayLiteral("kaira_editor"));

    const QString version = QStringLiteral("%1.%2.%3").arg(kaira::shared::kVersionMajor).arg(kaira::shared::kVersionMinor).arg(kaira::shared::kVersionPatch);

    KAboutData aboutData(QStringLiteral("kaira_editor"),
                         i18n("Kaira"),
                         version,
                         i18n("Kaira Game Engine Editor built using KDE Frameworks"),
                         KAboutLicense::GPL_V3);
    aboutData.setOrganizationDomain(QByteArrayLiteral("io.github.terra2o"));
    aboutData.setDesktopFileName(QStringLiteral("io.github.terra2o.kaira"));
    aboutData.setHomepage(QStringLiteral("https://github.com/terra2o/kaira"));
    aboutData.setBugAddress(QByteArrayLiteral("https://github.com/terra2o/kaira/issues"));
    KAboutData::setApplicationData(aboutData);

    KCrash::initialize();

    // KXmlGuiWindow sets Qt::WA_DeleteOnClose by default
    auto *window = new MainWindow();
    window->show();

    return app.exec();
}
