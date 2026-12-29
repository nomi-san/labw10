// SPDX-License-Identifier: GPL-2.0-or-later
// Writes a changed picture into a file
#pragma once
#include <QByteArray>
#include <QImage>
#include <QStringList>

namespace Save {

struct Format {
    QByteArray name; // as Qt calls it
    QString title;
    QStringList endings; // the usual one first
};
const QList<Format> &formats(); // those that can be written here
const Format *formatOf(const QString &file); // by its ending, or nothing
bool canWrite(const QByteArray &format);
QStringList filters(); // for the dialog that asks for a name, in the same order as the formats

// Returns 0, an error of the system, or -1. "from" is the photo that the picture was made of: its notes go into the new file. Can take some
// seconds.
int write(const QImage &picture, const QByteArray &file, const QByteArray &format, const QByteArray &from = {});

} // namespace Save
