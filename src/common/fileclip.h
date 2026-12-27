// SPDX-License-Identifier: GPL-2.0-or-later
// Files on the clipboard, and while they are dragged, in the ways that other programs understand
#pragma once
#include <QByteArrayList>

class QMimeData;

namespace FileClip {

struct Files {
    QByteArrayList addresses; // such as file:///home/anna/A%20photo.jpg. Other places can have files too: trash:///, smb://server/
    bool cut = false;         // They shall be moved.
};

QMimeData *data(const Files &files, bool dragged = false);
bool holds(const QMimeData *data); // This does not wait for the program that has the files, and read() does.
Files read(const QMimeData *data);

QByteArray fileOf(const QByteArray &address); // or nothing if it is not on this computer
QByteArray addressOf(const QByteArray &file);

} // namespace FileClip
