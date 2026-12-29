// SPDX-License-Identifier: GPL-2.0-or-later
// Several displays: next to each other, all with the same picture, or only one of them. And virtual ones, which exist only in memory.
// Other devices can show them over the network.
#pragma once
#include "outputs.h"

namespace Displays {

using States = QHash<QString, ScreenState>;
States now();

// Win+P is only for real ones, such as a projector. Then the virtual ones stay as they are.
enum Which { All, Real };
enum Use { Mixed, Duplicated, Extended, Single };
Use use(Which which = All);
States extended(Which which = All); // as they stood the last time
bool canDuplicate();
States duplicated(Which which = All);
States only(const QString &name, Which which = All);
// The others make room when one of them changes its size. Those with the same picture change together.
States with(const QString &name, const ScreenState &to);

// Remembers how they are now, for the next time and for the login screen. Not while only virtual ones are on, because then nobody
// would see anything after signing in the next time.
void save();

// Virtual displays. labwc adds one when it runs a rule in labwc/session/rc.xml, and each rule knows only one name. So there is a limit.
QStringList virtualNames();
QList<QSize> virtualSizes(); // the usual ones, the largest first
QList<int> virtualRates(); // in hertz
constexpr QSize smallest(640, 480), largest(2560, 1600); // or turned
QSize allowedSize(const QSize &wanted); // the closest one of the same shape
int allowedRate(double wanted);

// How it was when it last had a picture of its own, or how a new one starts: to the right of all others
ScreenState lastState(const QString &name);
// The real screen whose picture this one shows as well, or itself. It has the sizes to choose from.
const ScreenInfo &original(const ScreenInfo &screen);

} // namespace Displays
