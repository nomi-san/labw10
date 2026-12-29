// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/appscope.h"
#include "common/data.h"
#include "common/frames.h"
#include "common/screens.h"
#include "common/warmscreens.h"
#include "loginshare.h"
#include "shell.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QIcon>
#include <cstdio>
#include <malloc.h>
#include <string_view>

static const auto service = QStringLiteral("org.labw10.Shell");

int main(int argc, char **argv)
{
    if (argc > 1) { // send a command to the running shell
        QCoreApplication app(argc, argv);
        if (std::string_view(argv[1]) == "share-login") { // the installer does this before the desktop has ever run
            shareWithLogin();
            return 0;
        }
        QDBusMessage m = QDBusMessage::createMethodCall(service, QStringLiteral("/Shell"), service, QStringLiteral("Run"));
        m << QCoreApplication::arguments().mid(1).join(u' ');
        const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
        if (r.type() == QDBusMessage::ErrorMessage) {
            std::fprintf(stderr, "labw10-shell: %s\n", qPrintable(r.errorMessage()));
            return 1;
        }
        if (!r.arguments().value(0).toBool()) {
            std::fprintf(stderr, "labw10-shell: unknown command %s\n", argv[1]);
            return 2;
        }
        return 0;
    }

    // Otherwise Qt assumes that every panel is at the top left of its screen and opens menus in the wrong place.
    qputenv("QT_WAYLAND_DISABLE_FIXED_POSITIONS", "1");
    // Large pictures go straight back to the system when they are no longer needed.
    mallopt(M_MMAP_THRESHOLD, 512 * 1024);
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("labw10-shell"));
    Frames::install(&app);
    AppScope::install();
    QApplication::setQuitOnLastWindowClosed(false);
    Labw10::setGreyText(true);
    QApplication::setFont(Labw10::uiFont());
    QIcon::setFallbackSearchPaths(QIcon::fallbackSearchPaths() << QStringLiteral("/usr/share/icons")); // files there that belong to no theme, such as the logo of CachyOS
    if (QGuiApplication::platformName() != u"wayland") {
        std::fprintf(stderr, "labw10-shell needs a Wayland session\n");
        return 0; // nothing to gain from a restart
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerService(service)) {
        std::fprintf(stderr, "labw10-shell is already running\n");
        return 0;
    }
    WarmScreens::instance()->refresh(); // before anything else, so that nobody sees a white screen at night
    Labw10::setUpScreens();
    Labw10::awaitScreens();
    bus.registerObject(QStringLiteral("/Shell"), Shell::instance(), QDBusConnection::ExportScriptableContents);
    Shell::instance()->start();
    return app.exec();
}
