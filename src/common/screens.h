// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

namespace Labw10 {

// Sets the resolution and the scale of a screen as the settings want it. [screens] has a line for every screen: a resolution, a
// scale or both, such as DP-1=2560x1440@144 125%. An empty one leaves the screen as it is.
// isNew: it was just connected and has its own default again. Otherwise only a changed line has an effect.
void setUpScreen(const QString &name, bool isNew);

} // namespace Labw10
