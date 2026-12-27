// SPDX-License-Identifier: GPL-2.0-or-later
#include "about.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/filetype.h"
#include "common/runnable.h"
#include "common/thumbs.h"
#include "messages.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QStorageInfo>
#include <sys/stat.h>
#include <sys/sysmacros.h>

namespace About {

static QString tr(const char *text) { return QCoreApplication::translate("About", text); }

static QPixmap drawn(const QIcon &icon, int size, qreal dpr)
{
    QPixmap p = icon.pixmap(QSize(size, size), dpr);
    if (!p.isNull() && p.width() < size * dpr - 1) // There is none of this size.
        p = icon.pixmap(QSize(256, 256), 1).scaled(QSize(size, size) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    p.setDevicePixelRatio(dpr);
    return p;
}

QPixmap picture(const QByteArray &file, int size, qreal dpr)
{
    struct stat s{};
    const bool there = !lstat(file.constData(), &s);
    if (there && S_ISREG(s.st_mode))
        if (QImage small; small.load(Thumbs::nameOf(file, Thumbs::stored(qCeil(size * dpr)))) && small.text(Thumbs::timeKey).toLongLong() == s.st_mtim.tv_sec) {
            QPixmap p = QPixmap::fromImage(small.scaled(QSize(size, size) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            p.setDevicePixelRatio(dpr);
            return p;
        }
    const bool folder = S_ISDIR(s.st_mode);
    const QMimeType type = folder ? QMimeType() : FileType::of(file);
    QIcon icon;
    if (const Runnable r = folder ? Runnable() : Runnable::of(file, type.name()); r.isStarter())
        icon = Apps::icon(r.icon);
    for (const QString &name : (folder ? QStringLiteral("folder") : FileType::icons(type)).split(u';') + QStringList{QStringLiteral("text-x-generic")})
        if (icon.isNull() && QIcon::hasThemeIcon(name))
            icon = QIcon::fromTheme(name);
    return drawn(icon, size, dpr);
}

QStringList facts(const QByteArray &file)
{
    struct stat s{};
    const bool there = !lstat(file.constData(), &s), folder = S_ISDIR(s.st_mode);
    const QMimeType type = folder ? QMimeType() : FileType::of(file);
    const Runnable r = folder ? Runnable() : Runnable::of(file, type.name());
    const QString name = r.isStarter() ? r.name : FileType::nameOf(file);
    QStringList all{Messages::shown(name)};
    if (!there)
        return all;
    if (S_ISREG(s.st_mode) && !r.isStarter())
        all << tr("Type: %1").arg(FileType::words(type, name)) << tr("Size: %1").arg(Labw10::inBytes(s.st_size));
    const QDateTime made = folder ? QFileInfo(QFile::decodeName(file)).birthTime() : QDateTime(); // Not every drive knows it.
    return all << (made.isValid() ? tr("Date created: %1").arg(Labw10::dateAndTime(made)) : tr("Date modified: %1").arg(Labw10::dateAndTime(QDateTime::fromSecsSinceEpoch(s.st_mtim.tv_sec))));
}

QString driveName(const QByteArray &folder)
{
    const QStorageInfo s(QFile::decodeName(folder));
    const QString name = Messages::shown(s.displayName()).section(u'/', -1);
    return s.isRoot() || name.isEmpty() ? tr("Local Disk") : name;
}

QPixmap drivePicture(const QByteArray &folder, int size, qreal dpr)
{
    struct stat s{};
    bool removable = false;
    if (!stat(folder.constData(), &s)) // A part of a drive does not say it itself.
        for (const char *place : {"", "/.."})
            if (QFile f(QStringLiteral("/sys/dev/block/%1:%2%3/removable").arg(major(s.st_dev)).arg(minor(s.st_dev)).arg(QLatin1StringView(place))); f.open(QIODevice::ReadOnly))
                removable |= f.read(1) == "1";
    return drawn(QIcon::fromTheme(removable ? QStringLiteral("drive-removable-media") : QStringLiteral("drive-harddisk"), QIcon::fromTheme(QStringLiteral("drive-harddisk"))), size, dpr);
}

QStringList driveFacts(const QByteArray &folder)
{
    const QStorageInfo s(QFile::decodeName(folder));
    return {driveName(folder), tr("Space free: %1").arg(Labw10::inBytes(s.bytesAvailable())), tr("Total size: %1").arg(Labw10::inBytes(s.bytesTotal()))};
}

} // namespace About
