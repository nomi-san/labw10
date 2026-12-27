// SPDX-License-Identifier: GPL-2.0-or-later
// "Always on top". A program cannot ask labwc for that. But a rule in rc.xml can do it when a window opens, and such a rule may
// change other windows too. So this opens a window that nobody sees, whose name tells labwc what to do with those of Task Manager.
#pragma once

namespace OnTop {
void set(bool on);
}
