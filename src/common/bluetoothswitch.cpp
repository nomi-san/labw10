// SPDX-License-Identifier: GPL-2.0-or-later
// The system has switches for the wireless devices. BlueZ starts each time with all adapters on, except those that are blocked there.
//
// Many laptops have a switch of their own next to that of the adapter. It appears later and is on at every start, and then the kernel
// switches the others on too. What the system remembers of the time before brings back only the laptop's own one, and the adapter stays
// on. So all of them have to be changed together, and again after each start: by the login screen, and by the shell.
#include "bluetoothswitch.h"

#include <QDir>
#include <QFile>
#include <linux/rfkill.h>

namespace Labw10 {

bool bluetoothBlocked()
{
    const QDir all(QStringLiteral("/sys/class/rfkill"));
    for (const QString &name : all.entryList({QStringLiteral("rfkill*")})) {
        const auto read = [&](const char *what) {
            QFile f(all.filePath(name) + u'/' + QLatin1StringView(what));
            return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
        };
        if (read("type") == "bluetooth" && read("soft") == "1")
            return true;
    }
    return false;
}

void blockBluetooth(bool on)
{
    rfkill_event e = {};
    e.type = RFKILL_TYPE_BLUETOOTH;
    e.op = RFKILL_OP_CHANGE_ALL;
    e.soft = on;
    if (QFile f(QStringLiteral("/dev/rfkill")); !f.open(QIODevice::WriteOnly | QIODevice::Unbuffered) || f.write(reinterpret_cast<const char *>(&e), RFKILL_EVENT_SIZE_V1) < 0)
        qWarning("Bluetooth: /dev/rfkill: %s", qPrintable(f.errorString()));
}

} // namespace Labw10
