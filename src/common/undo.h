// SPDX-License-Identifier: GPL-2.0-or-later
// What can be taken back: the last things that were done to files, until the user signs out. The desktop and labw10-files both write it.
#pragma once
#include <QByteArray>
#include <QList>
#include <optional>

namespace Undo {

enum Kind { Rename, New, Link, Copy, Move, Bin };
// Whole paths. Something new has no "from". What was renamed has its old name there, and a starter the name that it showed.
struct Step { QByteArray from, to; };

void add(Kind kind, const QList<Step> &steps);
std::optional<Kind> last(); // what would be taken back now
std::optional<std::pair<Kind, QList<Step>>> take(); // It is no longer there afterwards.

} // namespace Undo
