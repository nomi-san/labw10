// SPDX-License-Identifier: GPL-2.0-or-later
// Puts the processes together that belong to one program, and sorts the programs into the three groups of the list.
#pragma once
#include "processes.h"

#include <QIcon>

class Toplevel;
struct App;

struct Program {
    enum Kind { Application, Background, System };
    Kind kind = Background;
    QString name;
    QIcon icon;
    QList<int> processes; // the main one comes first. None: the kernel
    QList<Toplevel *> windows;
    bool isShell = false; // the taskbar, which starts again by itself

    // For the list. Different from the id of its main process, which has a row of its own.
    quint64 id() const;
    static constexpr quint64 programBit = 1ull << 63, windowBit = 1ull << 62;
};

namespace Programs {

// Everything that runs right now, in no order
std::vector<Program> all();

// A name to show for a process
QString nameOf(const Process &p);
QIcon iconOf(const Process &p);

} // namespace Programs
