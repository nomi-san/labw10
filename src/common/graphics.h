// SPDX-License-Identifier: GPL-2.0-or-later
// How programs made with GTK 4 draw. Usually they use the graphics card. Where they cannot, they load a driver that does the same
// with the processor and takes about 100 MB. GTK can do without it, but it looks into its environment for that, and only when a
// program starts.
#pragma once

class QProcess;

namespace Graphics {

bool onCard();                  // what is set, or else whether programs can use a graphics card here
void prepare(QProcess &program); // before it starts
void share();                   // also with the programs that systemd and D-Bus start. For the shell, again after each change

} // namespace Graphics
