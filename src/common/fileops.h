// SPDX-License-Identifier: GPL-2.0-or-later
// Makes, links, renames and deletes files. Nothing here ever replaces a file. File names are bytes, because they need not be valid text.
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
Made makeFileWith(const QByteArray &folder, const QString &name, const QByteArray &content);
Made makeLink(const QByteArray &folder, const QString &name, const QByteArray &to);
int setLink(const QByteArray &link, const QByteArray &to); // lets it lead to something else. Returns 0 or the error.

// Gives it another name in the same folder. Returns 0 or the error, which is EEXIST if the name is taken.
int setName(const QByteArray &file, const QByteArray &name);
// To another place on the same drive. The folders are open ones, as for renameat().
int move(int folder, const QByteArray &file, int toFolder, const QByteArray &to);

// Puts it into the Recycle Bin that belongs to its drive, a link without what it leads to. "name" is then the whole path in there.
// Some drives have none, which gives an error too.
Made toBin(const QByteArray &file);

QByteArray clean(const QByteArray &file); // its whole path without "." and ".."
qsizetype stem(const QString &name, bool folder); // how long the name is without its extension
QString numbered(const QString &name, int number, bool folder); // "Notes (2).txt"
QByteArray numbered(const QByteArray &name, int number, bool folder);
// "Notes - Copy.txt" with " - Copy". A name that gets too long for a drive is made shorter before the extension.
QByteArray extended(const QByteArray &name, const QString &by, bool folder);

} // namespace FileOps
