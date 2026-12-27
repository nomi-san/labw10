// SPDX-License-Identifier: GPL-2.0-or-later
// Makes, links and renames files. Nothing here ever replaces a file. File names are bytes, because they need not be valid text.
#pragma once
#include <QByteArray>
#include <QString>

namespace FileOps {

struct Made {
    QByteArray name; // It has a number if the name was taken: "New folder (2)"
    int error = 0;   // from the system, such as EACCES
};
Made makeFolder(const QByteArray &folder, const QString &name);
Made makeFile(const QByteArray &folder, const QString &name, const QByteArray &like = {}); // empty, or with the content of another one
Made makeLink(const QByteArray &folder, const QString &name, const QByteArray &to);

// Gives it another name in the same folder. Returns 0 or the error, which is EEXIST if the name is taken.
int setName(const QByteArray &file, const QByteArray &name);

qsizetype stem(const QString &name, bool folder); // how long the name is without its extension
QString numbered(const QString &name, int number, bool folder); // "Notes (2).txt"

} // namespace FileOps
