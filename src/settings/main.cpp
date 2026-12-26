// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-settings [page]: the Settings app. A second start shows the window that is already open.
#include "common/data.h"
#include "common/frames.h"
#include "window.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("labw10-settings"));
    QGuiApplication::setDesktopFileName(QStringLiteral("labw10-settings"));
    const QString page = QApplication::arguments().value(1), service = QStringLiteral("org.labw10.Settings"), path = QStringLiteral("/Settings");

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && !bus.registerService(service)) {
        QDBusMessage m = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("Open"));
        m << page;
        return bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ErrorMessage;
    }

    Labw10::setGreyText(true);
    QApplication::setFont(Labw10::uiFont());
    Frames::install(&app);
    Window w;
    bus.registerObject(path, &w, QDBusConnection::ExportScriptableSlots);
    w.open(page);
    w.QWidget::show();
    return QApplication::exec();
}
