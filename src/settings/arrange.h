// SPDX-License-Identifier: GPL-2.0-or-later
// Where screens may stand: next to each other, without gaps and without overlapping.
#pragma once
#include <QList>
#include <QRect>

namespace Arrange {

// Puts r next to one of the others, as close as possible to where it is. Edges that nearly line up do so exactly.
QPoint beside(const QRect &r, const QList<QRect> &others, int nearly);

// Joins all screens after one of them (moved) got a new place or size, and starts at 0,0. keep is the one that stays.
QList<QRect> join(QList<QRect> screens, int moved, int nearly = 0);

// Makes room after the screen with this index changed its size, so that the others stay on their side of it.
QList<QRect> resized(QList<QRect> screens, int index, const QSize &size);

} // namespace Arrange
