// SPDX-License-Identifier: GPL-2.0-or-later
// Pictures on their way to another program. All of this can take a while, so it is for threads other than the main one.
#pragma once
#include <QByteArray>

class QImage;

namespace Pipes {

QByteArray png(const QImage &picture); // packed quickly instead of as small as possible
// Both close the pipe, and give up if the other side does nothing for some seconds.
bool write(int fd, const QByteArray &data);
// The answer is null, and not only empty, if they gave up or if there is more than "most".
QByteArray read(int fd, qsizetype most = 1 << 30, int seconds = 30); // A large picture takes some to pack on a slow computer.
bool isWhole(const QByteArray &png); // The other program has not stopped in the middle.

} // namespace Pipes
