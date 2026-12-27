// SPDX-License-Identifier: GPL-2.0-or-later
// What lies in the Recycle Bins of all drives (freedesktop.org, "The Desktop Trash")
#pragma once
#include <QByteArray>
#include <QList>

namespace Bins {

QList<QByteArray> all(); // Can take a moment on a slow drive.
void forget(const QList<QByteArray> &files); // Takes away the notes about where they were, of those that are no longer there.

} // namespace Bins
