// SPDX-License-Identifier: GPL-2.0-or-later
#include "filetype.h"

#include <QCoreApplication>
#include <QMimeDatabase>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace FileType {

static QString tr(const char *text) { return QCoreApplication::translate("FileType", text); }

QString nameOf(const QByteArray &file) { return QString::fromUtf8(file.mid(file.lastIndexOf('/') + 1)); }

static QByteArray beginning(const QByteArray &file)
{
    const int fd = open(file.constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return {};
    QByteArray data(4096, Qt::Uninitialized);
    data.truncate(qMax(ssize_t(0), read(fd, data.data(), data.size())));
    close(fd);
    return data;
}

QMimeType of(const QByteArray &given)
{
    QByteArray file = given;
    struct stat s;
    if (char real[PATH_MAX]; !lstat(given.constData(), &s) && S_ISLNK(s.st_mode) && realpath(given.constData(), real))
        file = real;
    const QMimeDatabase types;
    if (stat(file.constData(), &s))
        return {};
    if (S_ISDIR(s.st_mode))
        return types.mimeTypeForName(QStringLiteral("inode/directory"));
    const QString name = nameOf(file);
    if (const QList<QMimeType> byName = types.mimeTypesForFileName(name); byName.size() == 1)
        return byName.constFirst();
    return types.mimeTypeForFileNameAndData(name, S_ISREG(s.st_mode) ? beginning(file) : QByteArray());
}

QString words(const QMimeType &type, const QString &name)
{
    if (type.name() == u"inode/directory")
        return tr("File folder");
    if (type.name() == u"text/plain")
        return tr("Text Document");
    if (type.name() == u"application/x-desktop")
        return tr("Shortcut");
    if (type.name().startsWith(u"image/") && name.contains(u'.'))
        return tr("%1 File").arg(name.section(u'.', -1).toUpper());
    QString words = type.comment();
    if (!words.isEmpty())
        words[0] = words[0].toUpper();
    return words;
}

QString icons(const QMimeType &type) { return type.iconName() + u';' + type.genericIconName(); }

} // namespace FileType
