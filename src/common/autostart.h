// SPDX-License-Identifier: GPL-2.0-or-later
// The programs that are registered to start at sign-in, in the folders that all desktops share. Turning one off here counts
// only for this desktop.
#pragma once
#include <QList>
#include <QStringList>

struct StartupItem {
    QString id; // file name without .desktop
    QString name, icon, exec, path;
    bool terminal = false;
    bool helper = false; // works unseen, so it is not listed
    bool enabled = true;
    // What it used in its first seconds. -1: not measured yet
    qint64 cpu = -1;  // ms
    qint64 disk = -1; // bytes
};

namespace Autostart {

QStringList folders(); // the first ones win
QList<StartupItem> items();
void setEnabled(const QString &id, bool on);
void setMeasured(const QString &id, qint64 cpu, qint64 disk);

} // namespace Autostart
