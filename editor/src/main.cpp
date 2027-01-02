// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <KAboutData>
#include <KColorSchemeManager>
#include <KCrash>
#include <KIconTheme>
#include <KLocalizedString>
#include <kcolorscheme_version.h>

#include <QApplication>
#include <QIcon>

#include "mainwindow.h"

int main(int argc, char *argv[])
{
    KIconTheme::initTheme();

    QApplication app(argc, argv);

#ifdef Q_OS_WIN
    // keep the bundled breeze icon theme active so KIconEngine recolors icons
    // against the palette managed by KColorSchemeManager
    QIcon::setThemeName(QStringLiteral("breeze"));
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));
#endif

#if KCOLORSCHEME_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    // initialize before MainWindow so saved or system color schemes apply up front
    KColorSchemeManager::instance();
#else
    new KColorSchemeManager(&app);
#endif

    KLocalizedString::setApplicationDomain(QByteArrayLiteral("kaira_editor"));

    const QString version = QStringLiteral(KAIRA_VERSION);

    KAboutData aboutData(QStringLiteral("kaira_editor"),
                         i18n("Kaira"),
                         version,
                         i18n("Kaira Game Engine Editor built using KDE Frameworks"),
                         KAboutLicense::GPL_V3);
    aboutData.setOrganizationDomain(QByteArrayLiteral("io.github.terra2o"));
    aboutData.setDesktopFileName(QStringLiteral("io.github.terra2o.kaira"));
    aboutData.setHomepage(QStringLiteral("https://github.com/terra2o/kaira"));
    aboutData.setBugAddress(QByteArrayLiteral("https://github.com/terra2o/kaira/issues"));
    aboutData.setOtherText(i18n("The Kaira name and logo are trademarks excluded from the open-source licenses. All rights reserved."));
    aboutData.addCredit(QStringLiteral("Yiğit \"Kvaz\""), i18n("Kaira logo design (Discord: kvtwo)"), QString(), QString(), QString());
    KAboutData::setApplicationData(aboutData);

#ifdef Q_OS_WIN
    // load the rasterized icon directly so titlebars and About Kaira do not depend on hicolor or QtSvg
    const QIcon appIcon(QStringLiteral(":/icons/io.github.terra2o.kaira.png"));
#else
    // fall back to the embedded copy when running straight from the build directory
    const QIcon appIcon = QIcon::fromTheme(QStringLiteral("io.github.terra2o.kaira"), QIcon(QStringLiteral(":/icons/io.github.terra2o.kaira.svg")));
#endif
    app.setWindowIcon(appIcon);

    KCrash::initialize();

    // KXmlGuiWindow sets Qt::WA_DeleteOnClose by default
    auto *window = new MainWindow();
    window->show();

    return app.exec();
}
