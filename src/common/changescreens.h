// SPDX-License-Identifier: GPL-2.0-or-later
// Changes the screens and remembers that for the next time. For the Display page and for Win+P.
#pragma once
#include "displays.h"

class QWidget;

// ask: The screen could be black now, so this asks whether to keep that. Without an answer, everything goes back after 15 seconds. The
// question stands on this screen, or rather on one that somebody sees. If it belongs to a window, that one is faded meanwhile, and
// nothing is saved any more once it is closed.
// done: with false if the computer could not do it, or with true when it is saved
void changeScreens(QWidget *window, const Displays::States &to, const QString &screen, bool ask, std::function<void(bool)> done);
