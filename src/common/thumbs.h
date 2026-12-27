// SPDX-License-Identifier: GPL-2.0-or-later
// The small pictures of photos in ~/.cache/thumbnails, which all programs of the user share (freedesktop.org, "Thumbnail Managing Standard").
#pragma once
#include <QByteArray>
#include <QImage>
#include <QString>

class QImageReader;

namespace Thumbs {

inline const QString uriKey = QStringLiteral("Thumb::URI"), timeKey = QStringLiteral("Thumb::MTime"), widthKey = QStringLiteral("Thumb::Image::Width"),
                     heightKey = QStringLiteral("Thumb::Image::Height");

QByteArray address(const QByteArray &file); // file:///home/anna/A%20photo.jpg
int stored(int side);                       // the smallest size that is kept there and is large enough
QString nameOf(const QByteArray &file, int stored); // where its small picture is, or belongs. 1024 is there as well
QImage read(const QString &name, qint64 changed);   // that picture, or nothing if the photo has changed since. In seconds since 1970
QString maker();                            // the program that makes them: <size> <file>...

// Reads a picture in this size, with 8 bits for each colour. That takes much less time and memory than shrinking a large one afterwards.
QImage readIn(const QSize &size, QImageReader &reader);
QString failure(const QByteArray &file);    // this file is there if no picture could be made

} // namespace Thumbs
