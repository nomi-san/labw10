// SPDX-License-Identifier: GPL-2.0-or-later
// What kind of file something is
#pragma once
#include <QByteArray>
#include <QMimeType>

namespace FileType {

// The name says it. The beginning of the file is read only if the name says nothing, or could mean several things. A link is what it
// leads to.
QMimeType of(const QByteArray &file);
QString words(const QMimeType &type, const QString &name); // as Windows calls it: "Text Document", "JPG File"
QString icons(const QMimeType &type); // names in the icon theme with ";" between them, the best one first
QString nameOf(const QByteArray &file); // without its folder

} // namespace FileType
