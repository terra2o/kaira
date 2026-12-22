// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <KAboutData>

#include <QApplication>
#include <QMainWindow>

#include "kaira/runtime/engine.hpp"
#include "kaira/shared/version.hpp"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    const QString version = QStringLiteral("%1.%2.%3").arg(kaira::shared::kVersionMajor).arg(kaira::shared::kVersionMinor).arg(kaira::shared::kVersionPatch);

    KAboutData aboutData(QStringLiteral("Kaira Editor"), QStringLiteral("Kaira"), version);
    KAboutData::setApplicationData(aboutData);

    kaira::runtime::Engine engine;
    engine.init();

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("Kaira"));
    window.resize(1280, 720);
    window.show();

    const int exitCode = app.exec();
    engine.shutdown();
    return exitCode;
}
