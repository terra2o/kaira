// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <KAboutData>
#include <KCrash>
#include <KIconTheme>
#include <KLocalizedString>

#include <QApplication>
#include <QIcon>

#ifdef Q_OS_WIN
#include <KIconLoader>

#include <QEvent>
#include <QPalette>
#include <QStyleHints>
#include <QTimer>
#include <QWidget>
#endif

#include "mainwindow.h"

#ifdef Q_OS_WIN
namespace
{
bool isDarkColorScheme(const QPalette &palette)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) {
        return scheme == Qt::ColorScheme::Dark;
    }
#endif
    return palette.color(QPalette::Window).lightness() < 128;
}

class WindowsIconThemeSync : public QObject
{
public:
    explicit WindowsIconThemeSync(QApplication *app)
        : QObject(app)
        , m_app(app)
    {
        apply(false);
        m_app->installEventFilter(this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
            scheduleApply();
        });
#endif
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_app && event->type() == QEvent::ApplicationPaletteChange) {
            scheduleApply();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void scheduleApply()
    {
        if (m_pending) {
            return;
        }
        m_pending = true;
        // defer so QApplication finishes updating its palette before we read it
        QTimer::singleShot(0, this, [this]() {
            m_pending = false;
            apply(true);
        });
    }

    void apply(bool repaintWidgets)
    {
        const QPalette palette = m_app->palette();
        const QString targetTheme = isDarkColorScheme(palette) ? QStringLiteral("breeze-dark") : QStringLiteral("breeze");
        const bool themeChanged = (QIcon::themeName() != targetTheme);
        const bool paletteChanged = !m_initialized || (palette != m_lastPalette);
        if (!themeChanged && !paletteChanged) {
            return;
        }

        m_initialized = true;
        m_lastPalette = palette;

        if (themeChanged) {
            QIcon::setThemeName(targetTheme);
        }
        QIcon::setFallbackThemeName(QStringLiteral("breeze"));

        KIconLoader *loader = KIconLoader::global();
        if (themeChanged) {
            loader->reconfigure(QString());
        }
        loader->setCustomPalette(palette);
        KIconLoader::emitChange(KIconLoader::Desktop);
        KIconLoader::emitChange(KIconLoader::Toolbar);
        KIconLoader::emitChange(KIconLoader::MainToolbar);
        KIconLoader::emitChange(KIconLoader::Small);
        KIconLoader::emitChange(KIconLoader::Dialog);

        if (repaintWidgets) {
            const auto widgets = QApplication::allWidgets();
            for (QWidget *widget : widgets) {
                if (widget->isVisible()) {
                    widget->update();
                }
            }
        }
    }

    QApplication *m_app = nullptr;
    QPalette m_lastPalette;
    bool m_initialized = false;
    bool m_pending = false;
};
}
#endif

int main(int argc, char *argv[])
{
    KIconTheme::initTheme();

    QApplication app(argc, argv);

#ifdef Q_OS_WIN
    // sync icon theme and KIconLoader palette with Windows dark/light mode
    // when BreezeDark.colors is not bundled
    new WindowsIconThemeSync(&app);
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

    // fall back to the embedded copy when running straight from the build directory
    const QIcon appIcon = QIcon::fromTheme(QStringLiteral("io.github.terra2o.kaira"), QIcon(QStringLiteral(":/icons/io.github.terra2o.kaira.svg")));
    app.setWindowIcon(appIcon);

    KCrash::initialize();

    // KXmlGuiWindow sets Qt::WA_DeleteOnClose by default
    auto *window = new MainWindow();
    window->show();

    return app.exec();
}
