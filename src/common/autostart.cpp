// SPDX-License-Identifier: GPL-2.0-or-later
#include "autostart.h"
#include "data.h"
#include "desktopfile.h"

#include <QDir>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

namespace Autostart {

static const auto turnedOff = QStringLiteral("startup/disabled");

static QSettings &measured()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/startup.ini"), QSettings::IniFormat);
    return s;
}

QStringList folders()
{
    QStringList l;
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation))
        l << d + QStringLiteral("/autostart");
    return l;
}

QList<StartupItem> items()
{
    using namespace DesktopFile;
    QList<StartupItem> found;
    QSet<QString> seen;
    const QStringList off = Labw10::settings().value(turnedOff).toStringList();
    measured().sync(); // the taskbar program writes it
    for (const QString &dir : folders()) {
        for (const QString &file : QDir(dir).entryList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name)) {
            StartupItem i;
            i.id = file.chopped(8);
            if (seen.contains(i.id))
                continue;
            seen << i.id;
            const Group g = read(dir + u'/' + file).value(QStringLiteral("Desktop Entry"));
            i.exec = g.value(QStringLiteral("Exec"));
            // "Hidden" means that the user has deleted it, and GNOME writes the other one for that.
            if (i.exec.isEmpty() || yes(g, QStringLiteral("Hidden")) || g.value(QStringLiteral("X-GNOME-Autostart-enabled")).compare(u"false", Qt::CaseInsensitive) == 0 || !isForUs(g))
                continue;
            i.name = text(g, QStringLiteral("Name"));
            if (i.name.isEmpty())
                i.name = i.id;
            i.icon = g.value(QStringLiteral("Icon"));
            i.path = g.value(QStringLiteral("Path"));
            i.terminal = yes(g, QStringLiteral("Terminal"));
            // Some that ask not to be displayed do show something, such as an icon in the tray. Those have an icon here too.
            i.helper = yes(g, QStringLiteral("NoDisplay")) && i.icon.isEmpty();
            i.enabled = !off.contains(i.id);
            i.cpu = measured().value(i.id + QStringLiteral("/cpu"), -1).toLongLong();
            i.disk = measured().value(i.id + QStringLiteral("/disk"), -1).toLongLong();
            found << i;
        }
    }
    return found;
}

void setEnabled(const QString &id, bool on)
{
    QSettings &s = Labw10::settings();
    QStringList off = s.value(turnedOff).toStringList();
    off.removeAll(id);
    off.removeAll(QString());
    if (!on)
        off << id;
    s.setValue(turnedOff, off.isEmpty() ? QVariant(QString()) : QVariant(off));
    s.sync();
}

void setMeasured(const QString &id, qint64 cpu, qint64 disk)
{
    measured().setValue(id + QStringLiteral("/cpu"), cpu);
    measured().setValue(id + QStringLiteral("/disk"), disk);
}

} // namespace Autostart
