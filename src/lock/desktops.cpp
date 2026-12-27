// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktops.h"
#include "common/desktopfile.h"

#include <QDir>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

static bool isThere(const QString &program) { return !program.isEmpty() && !QStandardPaths::findExecutable(program).isEmpty(); }

QList<Desktop> Desktop::all()
{
    const Desktop own{QStringLiteral("labw10"), QStringLiteral("labw10"), {}, QStringLiteral("labw10:wlroots")};
    const QString test = qEnvironmentVariable("LABW10_DESKTOPS"); // another folder than the ones of the system, for tests
    const QStringList roots = test.isEmpty() ? QStringList{QStringLiteral("/usr/local/share"), QStringLiteral("/usr/share")} : QStringList{test};
    const bool startsXorg = isThere(QStringLiteral("startx")) && isThere(QStringLiteral("Xorg"));
    QList<Desktop> others;
    QSet<QString> seen{own.id};
    for (const bool xorg : {false, true}) {
        for (const QString &root : roots) {
            const QDir folder(root + (xorg ? QStringLiteral("/xsessions") : QStringLiteral("/wayland-sessions")));
            for (const QFileInfo &f : folder.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files)) {
                const QFileInfo real(f.canonicalFilePath()); // openSUSE has several links to the same desktop
                const DesktopFile::Group g = DesktopFile::read(real.filePath()).value(QStringLiteral("Desktop Entry"));
                Desktop d{real.completeBaseName(), DesktopFile::text(g, QStringLiteral("Name")), real.filePath(), DesktopFile::list(g.value(QStringLiteral("DesktopNames"))).join(u':'), xorg};
                const QString program = g.value(QStringLiteral("TryExec"), g.value(QStringLiteral("Exec")).section(u' ', 0, 0));
                if ((xorg && !startsXorg) || d.name.isEmpty() || !isThere(program) || DesktopFile::yes(g, QStringLiteral("Hidden")) || DesktopFile::yes(g, QStringLiteral("NoDisplay")))
                    continue;
                if (xorg) // some come in both kinds, with the same name
                    for (const Desktop &o : std::as_const(others))
                        if (o.name == d.name && !o.xorg)
                            d.name += QStringLiteral(" (X11)");
                if (xorg)
                    d.id += QStringLiteral("-x11"); // the files of both kinds can have the same name too
                if (seen.contains(d.id))
                    continue;
                seen.insert(d.id);
                others << d;
            }
        }
    }
    std::sort(others.begin(), others.end(), [](const Desktop &a, const Desktop &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return QList<Desktop>{own} + others;
}
