// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-taskmgr [tab]: Task Manager. A second start shows the window that is already open.
#include "common/toplevels.h"
#include "state.h"
#include "window.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QSettings>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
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
