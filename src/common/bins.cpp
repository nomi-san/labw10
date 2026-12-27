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

static QByteArray home() { return QFile::encodeName(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)) + "/Trash/"; }

// The folders of the bins, with "/" at the end
static QByteArrayList folders()
{
    QByteArrayList all{home()};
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

bool isBin(const QByteArray &folder)
{
    if (!folder.endsWith("/files"))
        return false;
    const QByteArray bin = folder.chopped(5), user = QByteArray::number(getuid());
    return bin == home() || bin.endsWith("/.Trash-" + user + '/') || bin.endsWith("/.Trash/" + user + '/');
}

QByteArray fileOf(const QByteArray &address)
{
    QByteArray name = QByteArray::fromPercentEncoding(address.mid(address.indexOf(':') + 1));
    while (name.startsWith('/'))
        name.remove(0, 1);
    const qsizetype end = name.indexOf('/') < 0 ? name.size() : name.indexOf('/');
    const QByteArray inside = name.mid(end); // of a folder in the bin
    name.truncate(end);
    if (name.isEmpty())
        return {};
    if (!name.startsWith('\\')) // "`" says that the next letter is only a letter.
        return home() + "files/" + (name.startsWith('`') ? name.mid(1) : name) + inside;
    QByteArray file;
    for (qsizetype i = 0; i < name.size(); ++i)
        file += name[i] == '\\' ? '/' : name[i] == '`' && i + 1 < name.size() ? name[++i] : name[i];
    return isBin(file.left(file.lastIndexOf('/'))) ? file + inside : QByteArray();
}

void forget(const QList<QByteArray> &files)
{
    QSet<QByteArray> bins;
    for (const QByteArray &file : files) {
        const qsizetype end = file.lastIndexOf('/');
        struct stat s;
        if (!isBin(file.left(end)) || !lstat(file.constData(), &s))
            continue;
        const QByteArray bin = file.left(end - 5);
        unlink((bin + "info/" + file.mid(end + 1) + ".trashinfo").constData());
        bins.insert(bin);
    }
    for (const QByteArray &bin : bins)
        unlink((bin + "directorysizes").constData()); // Others make it again when they need it.
}

} // namespace Bins
