// SPDX-License-Identifier: GPL-2.0-or-later
// The night light alone, to try it on a computer whose display hardware can do it. It follows the settings file that
// LABW10_SETTINGS names. A line on the standard input: "refresh" after a change of that file, "preview 60", or "end".
#include "common/data.h"
#include "common/warmscreens.h"

#include <QGuiApplication>
#include <QSettings>
#include <QSocketNotifier>
#include <cstdio>
#include <unistd.h>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    WarmScreens::instance()->refresh();
    QSocketNotifier in(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&in, &QSocketNotifier::activated, [] {
        char text[64];
        const ssize_t n = read(STDIN_FILENO, text, sizeof text);
        const QByteArray line = QByteArray(text, qMax<ssize_t>(0, n)).trimmed();
        if (line.isEmpty() || line == "end")
            return QCoreApplication::quit();
        if (line.startsWith("preview "))
            return WarmScreens::instance()->preview(line.mid(8).toInt());
        Labw10::settings().sync();
        WarmScreens::instance()->refresh();
    });
    return QGuiApplication::exec();
}
