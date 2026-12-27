// SPDX-License-Identifier: GPL-2.0-or-later
#include "bins.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Bins {

static QByteArrayList names(const QByteArray &folder)
{
    QByteArrayList all;
    if (DIR *d = opendir(folder.constData())) {
        while (const dirent *e = readdir(d))
            if (qstrcmp(e->d_name, ".") && qstrcmp(e->d_name, ".."))
                all << QByteArray(e->d_name);
        closedir(d);
    }
    return all;
}

// The folders of the bins, with "/" at the end
static QByteArrayList folders()
{
    QByteArrayList all{QFile::encodeName(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)) + "/Trash/"};
    const QByteArray user = QByteArray::number(getuid());
    for (const QStorageInfo &drive : QStorageInfo::mountedVolumes()) {
        const QByteArray top = QFile::encodeName(drive.rootPath()) + (drive.isRoot() ? "" : "/");
        for (const QByteArray &bin : {QByteArray(top + ".Trash/" + user), QByteArray(top + ".Trash-" + user)}) {
            struct stat s;
            if (!lstat(bin.constData(), &s) && S_ISDIR(s.st_mode) && s.st_uid == getuid())
                all << bin + '/';
        }
    }
    return all;
}

QList<QByteArray> all()
{
    QList<QByteArray> files;
    QSet<std::pair<quint64, quint64>> seen; // One drive can be connected to several folders.
    for (const QByteArray &bin : folders()) {
        struct stat s;
        if (stat((bin + "files").constData(), &s) || seen.contains({s.st_dev, s.st_ino}))
            continue;
        seen.insert({s.st_dev, s.st_ino});
        for (const QByteArray &n : names(bin + "files"))
            files << bin + "files/" + n;
    }
    return files;
}

void forget(const QList<QByteArray> &files)
{
    QSet<QByteArray> bins;
    for (const QByteArray &file : files) {
        const qsizetype end = file.lastIndexOf('/');
        struct stat s;
        if (!file.left(end).endsWith("/files") || !lstat(file.constData(), &s))
            continue;
        const QByteArray bin = file.left(end - 5);
        unlink((bin + "info/" + file.mid(end + 1) + ".trashinfo").constData());
        bins.insert(bin);
    }
    for (const QByteArray &bin : bins)
        unlink((bin + "directorysizes").constData()); // Others make it again when they need it.
}

} // namespace Bins
