// SPDX-License-Identifier: GPL-2.0-or-later
// How much processor time a program gets when several want it, and which processors it may use
#pragma once
#include <QList>
#include <QString>

class QWidget;

namespace Scheduling {

// The classes of Windows, each for a range of the "nice" values of Linux
enum Priority { High, AboveNormal, Normal, BelowNormal, Low };
Priority priorityOf(int nice);
QString nameOf(Priority p);

// Asks first. Giving a program more needs the password, and so does a program of the system.
void setPriority(QWidget *window, int pid, const QString &name, Priority p);

// Shows the window "Processor affinity".
void chooseProcessors(QWidget *window, int pid, const QString &name);

} // namespace Scheduling
