// SPDX-License-Identifier: GPL-2.0-or-later
// Ends programs. They are asked first, and what still runs a few seconds later is ended by force. For a program of the system
// there is a warning, and Linux asks for the password.
#pragma once
#include <QList>

class QString;
class QWidget;

namespace Ending {

enum Question {
    Never,   // only for programs of the system
    Process, // as the tab "Details" does it
    Tree,    // with all processes that were started from it
};

// The processes of one program, the main one first. An empty name stands for several programs.
// warn: like a program of the system, because the desktop needs this one.
void end(QWidget *window, const QList<int> &processes, const QString &name, bool warn, Question question = Never);

// These and everything that was started from them, the given ones first
QList<int> tree(const QList<int> &processes);

} // namespace Ending
