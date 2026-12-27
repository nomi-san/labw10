// SPDX-License-Identifier: GPL-2.0-or-later
// The small pictures of photos in ~/.cache/thumbnails, which all programs of the user share (freedesktop.org, "Thumbnail Managing Standard").
#pragma once
#include <QByteArray>
#include <QString>

namespace Thumbs {

inline const QString uriKey = QStringLiteral("Thumb::URI"), timeKey = QStringLiteral("Thumb::MTime"), widthKey = QStringLiteral("Thumb::Image::Width"),
                     heightKey = QStringLiteral("Thumb::Image::Height");

QByteArray address(const QByteArray &file); // file:///home/anna/A%20photo.jpg
int stored(int side);                       // the smallest size that is kept there and is large enough
QString nameOf(const QByteArray &file, int stored); // where its small picture is, or belongs
QString failure(const QByteArray &file);    // this file is there if no picture could be made

} // namespace Thumbs
