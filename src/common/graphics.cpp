// SPDX-License-Identifier: GPL-2.0-or-later
#include "graphics.h"
#include "data.h"

#include <QDir>
#include <QProcess>
#include <QSettings>

namespace Graphics {

static const auto variable = QStringLiteral("GSK_RENDERER"), simple = QStringLiteral("cairo");

bool onCard()
{
    const QString set = Labw10::settings().value(QStringLiteral("graphics/gtk4")).toString();
    if (set == u"on" || set == u"off")
        return set == u"on";
    // If labwc draws without the card (pixman), it does not take pictures from there either.
    return qEnvironmentVariable("WLR_RENDERER") != u"pixman" && qEnvironmentVariable("GSK_RENDERER") != simple &&
           !QDir(QStringLiteral("/dev/dri")).entryList({QStringLiteral("renderD*")}, QDir::System).isEmpty();
}

void prepare(QProcess &program)
{
    Labw10::settings().sync(); // not every program watches the file
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    if (!onCard())
        e.insert(variable, simple);
    else if (e.value(variable) == simple)
        e.remove(variable);
    program.setProcessEnvironment(e);
}

void share()
{
    static bool last = true; // nobody has been told anything yet
    const bool now = onCard();
    if (std::exchange(last, now) == now)
        return;
    // dbus-daemon cannot forget a variable, but GTK ignores an empty one. It also tells systemd, which can forget. dbus-broker keeps
    // nothing of its own.
    QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), now
        ? QStringLiteral("systemctl --user -q is-active dbus-broker || dbus-update-activation-environment GSK_RENDERER=; systemctl --user unset-environment GSK_RENDERER")
        : QStringLiteral("dbus-update-activation-environment --systemd GSK_RENDERER=cairo")});
}

} // namespace Graphics
