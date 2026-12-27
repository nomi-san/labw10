// SPDX-License-Identifier: GPL-2.0-or-later
// What the windows show about a file: its picture, and next to it a few facts
#pragma once
#include <QPixmap>
#include <QStringList>

namespace About {

QPixmap picture(const QByteArray &file, int size, qreal dpr); // the small one that is kept for a photo, or the icon of its kind
QStringList facts(const QByteArray &file); // The first one is its name.

// The drive that a folder is on
QString driveName(const QByteArray &folder);
QPixmap drivePicture(const QByteArray &folder, int size, qreal dpr);
QStringList driveFacts(const QByteArray &folder);

} // namespace About
