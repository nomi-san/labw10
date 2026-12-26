// SPDX-License-Identifier: GPL-2.0-or-later
// Ends programs. They are asked first, and what still runs a few seconds later is ended by force. For a program of the system
// there is a warning, and Linux asks for the password.
#pragma once
#include <QList>

class QString;
class QWidget;

namespace Ending {

// The processes of one program, the main one first. warn: also for the user's own programs, because the desktop needs this one.
void end(QWidget *window, const QList<int> &processes, const QString &name, bool warn);

} // namespace Ending
