// SPDX-License-Identifier: GPL-2.0-or-later
// What lies in the Recycle Bins of all drives (freedesktop.org, "The Desktop Trash")
#pragma once
#include <QByteArray>
#include <QList>

namespace Bins {

QList<QByteArray> all(); // Can take a moment on a slow drive.
// Whether this folder holds the files of a bin
bool isBin(const QByteArray &folder);
// GNOME and PCManFM-Qt call them trash:///Notes.txt. Those in the bins of other drives have the whole path in their name.
QByteArray fileOf(const QByteArray &address);
void forget(const QList<QByteArray> &files); // Takes away the notes about where they were, of those that are no longer there.

} // namespace Bins
