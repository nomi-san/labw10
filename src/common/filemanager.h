// SPDX-License-Identifier: GPL-2.0-or-later
// What the file manager does for other programs. File names are bytes, because they need not be valid text.
#pragma once
#include <QByteArrayList>

namespace FileManager {

void open(const QByteArrayList &folders);       // with the program that the user has chosen for them
void show(const QByteArrayList &files);         // opens their folder and selects them
void properties(const QByteArrayList &files);   // opens the window with their properties

} // namespace FileManager
