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
// The parts of a command line. .desktop files have rules of their own for quotes and backslashes.
QStringList splitCommand(const QString &exec);
QString joinCommand(const QStringList &parts); // the other way round, for Exec=
QString escaped(const QString &text); // for any other value
QString unescaped(const QString &value);
bool yes(const Group &g, const QString &key);

// Gives a .desktop file another name to show, in all languages. Its file keeps its own name. Returns 0 or the error.
int setName(const QByteArray &file, const QString &name);
// Changes these lines and leaves the others as they are. The values are already escaped, and empty ones take their lines away.
int change(const QByteArray &file, const QList<std::pair<QString, QString>> &values);

// Whether the user has not deleted it and its program is there
bool isUsable(const Group &g);
// The same, and it is meant for this desktop
bool isForUs(const Group &g);

} // namespace DesktopFile
