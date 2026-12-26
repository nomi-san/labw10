// SPDX-License-Identifier: GPL-2.0-or-later
// Reads .desktop files, which describe programs.
#pragma once
#include <QHash>
#include <QStringList>

namespace DesktopFile {

using Group = QHash<QString, QString>;
QHash<QString, Group> read(const QString &file);

QString text(const Group &g, const QString &key); // in the user's language
QStringList list(const QString &value);
bool yes(const Group &g, const QString &key);

// Whether the program is there and meant for this desktop
bool isForUs(const Group &g);

} // namespace DesktopFile
