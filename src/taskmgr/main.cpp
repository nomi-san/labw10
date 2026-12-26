// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-taskmgr [tab]: Task Manager. A second start shows the window that is already open.
// labw10-taskmgr --run: the window "Run", which starts a program by its name
#include "common/appscope.h"
#include "common/toplevels.h"
#include "rundialog.h"
#include "state.h"
#include "window.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QProcess>
#include <QSettings>
#include <QTimer>

static int run()
{
    QGuiApplication::setDesktopFileName(QStringLiteral("labw10-run"));
    if (!QDBusConnection::sessionBus().registerService(QStringLiteral("org.labw10.Run")))
        return 0; // it is open already
    RunDialog d;
    d.exec();
    // It takes a moment until the new program has its group in systemd, and longer if a password has to be typed.
    QTimer t;
    QObject::connect(&t, &QTimer::timeout, qApp, [] {
        if (!qApp->findChild<QProcess *>())
            QCoreApplication::quit();
    });
    t.start(500);
    return QApplication::exec();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    AppScope::install();
    if (QApplication::arguments().value(1) == u"--run")
        return run();
    QApplication::setApplicationName(QStringLiteral("labw10-taskmgr"));
    QGuiApplication::setDesktopFileName(QStringLiteral("labw10-taskmgr"));
    const QString tab = QApplication::arguments().value(1), service = QStringLiteral("org.labw10.TaskManager"), path = QStringLiteral("/TaskManager");

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && !bus.registerService(service)) {
        QDBusMessage m = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("Open"));
        m << tab;
        return bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ErrorMessage;
    }

    Toplevels::instance(); // starts to follow the open windows
    Window w;
    bus.registerObject(path, &w, QDBusConnection::ExportScriptableSlots);
    w.open(tab);
    if (state().value(QStringLiteral("maximized")).toBool())
        w.showMaximized();
    else
        w.show();
    return QApplication::exec();
}
