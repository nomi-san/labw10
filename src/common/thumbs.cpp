// SPDX-License-Identifier: GPL-2.0-or-later
#include "thumbs.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QImageReader>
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
    return place(stored == 128 ? QStringLiteral("normal") : stored == 256 ? QStringLiteral("large") : stored == 512 ? QStringLiteral("x-large") : QStringLiteral("xx-large"), file);
}

QImage read(const QString &name, qint64 changed)
{
    const QImage i = QFile::exists(name) ? QImage(name, "PNG") : QImage(); // for a missing file, Qt would load the code for all formats
    return i.text(timeKey).toLongLong() == changed ? i : QImage();
}

QString maker()
{
    const QString beside = QCoreApplication::applicationDirPath() + QStringLiteral("/../libexec/labw10-thumbnailer");
    return QFileInfo::exists(beside) ? beside : QStringLiteral(LABW10_LIBEXEC "/labw10-thumbnailer");
}

QString failure(const QByteArray &file) { return place(QStringLiteral("fail/labw10"), file); }

QImage readIn(const QSize &size, QImageReader &reader)
{
    const QSize full = reader.size(); // as it lies in the file, not turned
    const bool turned = reader.autoTransform() && reader.transformation() & QImageIOHandler::TransformationRotate90;
    const QSize small = turned ? size.transposed() : size;
    // One with 16 bits for each colour would be read as a whole all the same, and then shrunk with all these bits, which no screen shows.
    if (full.isValid() && small.width() < full.width() && small.height() < full.height() && QImage::toPixelFormat(reader.imageFormat()).redSize() <= 8)
        reader.setScaledSize(small);
    QImage i = reader.read();
    if (!i.isNull())
        i.convertTo(i.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32); // in the same memory
    return i.isNull() || i.size() == size ? i : i.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

} // namespace Thumbs
