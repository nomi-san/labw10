// SPDX-License-Identifier: GPL-2.0-or-later
// The section [screens] of the settings file: one line for each screen, such as "1920x1080@60 125% +1920+0 portrait".
// Everything in it is optional. "off" turns the screen off.
#pragma once
#include "outputs.h"

namespace Labw10 {

ScreenState screenState(const QString &text, const ScreenInfo &screen); // what the text leaves out stays as it is now
QString screenText(const ScreenState &state);
int recommendedScale(const ScreenInfo &screen); // in percent: what Windows would choose, so that letters have a normal size

// Sets up the screens as the settings say, now and whenever a screen is connected. Call it again after the settings changed.
// What other programs changed in the meantime stays. A screen without settings gets the recommended scale.
void setUpScreens();

// Waits until that is done. At the start of a program, so that its windows are not painted in the wrong size first.
void awaitScreens();

} // namespace Labw10
