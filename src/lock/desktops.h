// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QList>
#include <QString>

// A desktop that can be started from the login screen. The first one is labw10 itself.
struct Desktop
{
    QString id, name, file, kinds; // kinds: what goes into XDG_CURRENT_DESKTOP
    bool xorg = false; // needs an Xorg, which nobody has started yet

    static QList<Desktop> all();
};
