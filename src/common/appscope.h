// SPDX-License-Identifier: GPL-2.0-or-later
// Gives every program that is started its own group in systemd. Task Manager then sees which processes belong together, also
// when a program starts others that no longer know their parent.
#pragma once

namespace AppScope {
void install(); // from now on, for everything that Apps starts
}
