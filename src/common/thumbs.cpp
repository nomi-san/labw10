// SPDX-License-Identifier: GPL-2.0-or-later
#include "thumbs.h"

#include <QCryptographicHash>
#include <QStandardPaths>

namespace Thumbs {

// Written exactly like GLib does it, so that the pictures of other programs are found.
QByteArray address(const QByteArray &file) { return "file://" + file.toPercentEncoding("!$&'()*+,/:=@"); }

int stored(int side) { return side <= 128 ? 128 : side <= 256 ? 256 : 512; }

static QString place(const QString &folder, const QByteArray &file)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/thumbnails/") + folder + u'/'
        + QString::fromLatin1(QCryptographicHash::hash(address(file), QCryptographicHash::Md5).toHex()) + QStringLiteral(".png");
}

QString nameOf(const QByteArray &file, int stored)
{
    return place(stored == 128 ? QStringLiteral("normal") : stored == 256 ? QStringLiteral("large") : QStringLiteral("x-large"), file);
}

QString failure(const QByteArray &file) { return place(QStringLiteral("fail/labw10"), file); }

} // namespace Thumbs
