// SPDX-License-Identifier: GPL-2.0-or-later
#include "fileops.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <functional>

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace FileOps {

QByteArray clean(const QByteArray &file)
{
    const QString text = QString::fromUtf8(file);
    return text.toUtf8() == file ? QDir::cleanPath(text).toUtf8() : file;
}

qsizetype stem(const QString &name, bool folder)
{
    if (folder)
        return name.size();
    if (const QString known = QMimeDatabase().suffixForFileName(name); !known.isEmpty() && known.size() + 1 < name.size())
        return name.size() - known.size() - 1;
    // An extension that nobody knows. "Report v1.2 for Anna" has none.
    const qsizetype dot = name.lastIndexOf(u'.'), length = name.size() - dot - 1;
    const auto part = QStringView(name).mid(dot + 1);
    return dot > 0 && length > 0 && length <= 10 && std::all_of(part.begin(), part.end(), [](QChar c) { return c.isLetterOrNumber() || c == u'_' || c == u'-' || c == u'~'; }) ? dot : name.size();
}

QString numbered(const QString &name, int number, bool folder)
{
    return number < 2 ? name : QString::fromUtf8(extended(name.toUtf8(), QStringLiteral(" (%1)").arg(number), folder));
}

QByteArray numbered(const QByteArray &name, int number, bool folder) { return number < 2 ? name : extended(name, QStringLiteral(" (%1)").arg(number), folder); }

QByteArray extended(const QByteArray &name, const QString &by, bool folder)
{
    const QString text = QString::fromUtf8(name);
    const bool valid = text.toUtf8() == name; // other names have no extension that anybody could tell
    const qsizetype end = valid ? stem(text, folder) : 0;
    QByteArray before = valid ? text.left(end).toUtf8() : name;
    const QByteArray after = by.toUtf8() + (valid ? text.mid(end).toUtf8() : QByteArray());
    while (before.size() > 1 && before.size() + after.size() > NAME_MAX) { // not in the middle of a letter
        while (before.size() > 1 && (uchar(before.back()) & 0xc0) == 0x80)
            before.chop(1);
        before.chop(1);
    }
    return before + after;
}

// Tries one name after another. Only the system itself can tell whether a name is free, because others make files too.
static Made make(const QString &name, bool folder, const std::function<int(const QByteArray &)> &attempt)
{
    for (int n = 1; n < 10000; ++n) {
        const QByteArray now = numbered(name, n, folder).toUtf8();
        if (attempt(now) == 0)
            return {now, 0};
        if (errno != EEXIST)
            return {{}, errno};
    }
    return {{}, EEXIST};
}

Made makeFolder(const QByteArray &folder, const QString &name)
{
    return make(name, true, [&](const QByteArray &n) { return mkdir((folder + '/' + n).constData(), 0777); });
}

Made makeLink(const QByteArray &folder, const QString &name, const QByteArray &to)
{
    struct stat s;
    return make(name, stat(to.constData(), &s) == 0 && S_ISDIR(s.st_mode), [&](const QByteArray &n) { return symlink(to.constData(), (folder + '/' + n).constData()); });
}

int setLink(const QByteArray &link, const QByteArray &to)
{
    struct stat s;
    if (lstat(link.constData(), &s))
        return errno;
    if (!S_ISLNK(s.st_mode))
        return EINVAL;
    const Made fresh = makeLink(link.left(link.lastIndexOf('/')), QStringLiteral(".labw10-link"), to);
    if (fresh.error)
        return fresh.error;
    const QByteArray file = link.left(link.lastIndexOf('/') + 1) + fresh.name;
    if (!::rename(file.constData(), link.constData())) // takes the place of the old one at once
        return 0;
    const int error = errno;
    unlink(file.constData());
    return error;
}

static int put(const char *data, ssize_t size, int to)
{
    for (ssize_t done = 0; done < size;) {
        const ssize_t w = write(to, data + done, size - done);
        if (w < 0 && errno != EINTR)
            return errno;
        done += qMax(ssize_t(0), w);
    }
    return 0;
}

static int fill(int from, int to)
{
    char data[65536];
    for (;;) {
        const ssize_t n = read(from, data, sizeof data);
        if (n == 0)
            return 0;
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return errno;
        }
        if (const int error = put(data, n, to))
            return error;
    }
}

static Made makeFilled(const QByteArray &folder, const QString &name, const std::function<int(int)> &fill)
{
    int to = -1;
    Made made = make(name, false, [&](const QByteArray &n) { return (to = open((folder + '/' + n).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666)) < 0 ? -1 : 0; });
    if (to >= 0) {
        made.error = fill(to);
        if (close(to) && !made.error)
            made.error = errno;
        if (made.error) // half a file is of no use
            unlink((folder + '/' + made.name).constData());
    }
    return made;
}

Made makeFile(const QByteArray &folder, const QString &name, const QByteArray &like)
{
    if (like.isEmpty())
        return makeFilled(folder, name, [](int) { return 0; });
    const int from = open(like.constData(), O_RDONLY | O_CLOEXEC);
    if (from < 0)
        return {{}, errno};
    const Made made = makeFilled(folder, name, [from](int to) { return fill(from, to); });
    close(from);
    return made;
}

Made makeFileWith(const QByteArray &folder, const QString &name, const QByteArray &content)
{
    return makeFilled(folder, name, [&content](int to) { return put(content.constData(), content.size(), to); });
}

int move(int folder, const QByteArray &file, int toFolder, const QByteArray &to)
{
    if (!renameat2(folder, file.constData(), toFolder, to.constData(), RENAME_NOREPLACE))
        return 0;
    const int error = errno;
    struct stat a, b;
    if (error == EEXIST && !fstatat(folder, file.constData(), &a, AT_SYMLINK_NOFOLLOW) && !fstatat(toFolder, to.constData(), &b, AT_SYMLINK_NOFOLLOW) && a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_nlink == 1)
        return renameat(folder, file.constData(), toFolder, to.constData()) ? errno : 0; // only capital letters change, on a drive that does not tell them apart
    if (error != EINVAL && error != ENOSYS)
        return error;
    // Some drives cannot promise that nothing is replaced, so look first.
    if (!fstatat(toFolder, to.constData(), &b, AT_SYMLINK_NOFOLLOW))
        return EEXIST;
    if (errno != ENOENT)
        return errno;
    return renameat(folder, file.constData(), toFolder, to.constData()) ? errno : 0;
}

static int move(const QByteArray &file, const QByteArray &to) { return move(AT_FDCWD, file, AT_FDCWD, to); }

int setName(const QByteArray &file, const QByteArray &name)
{
    const QByteArray to = file.left(file.lastIndexOf('/') + 1) + name;
    return to == file ? 0 : move(file, to);
}

// --- the Recycle Bin, as all Linux desktops share it (freedesktop.org, "The Desktop Trash") ---

static bool isFolder(const QByteArray &path, struct stat &s) { return !lstat(path.constData(), &s) && S_ISDIR(s.st_mode); }

// Moves it into the bin in this folder. "path" is what the bin remembers about where it was.
static Made intoBin(const QByteArray &file, const QByteArray &bin, const QByteArray &path)
{
    for (const char *part : {"/files", "/info"})
        if (mkdir((bin + part).constData(), 0700) && errno != EEXIST)
            return {{}, errno};
    QByteArray name = file.mid(file.lastIndexOf('/') + 1);
    if (name.size() > 235) { // The note about it has a longer name. It is not cut in the middle of a letter.
        name.truncate(235);
        while (name.size() > 1 && (uchar(name.back()) & 0xc0) == 0x80)
            name.chop(1);
        name.chop(uchar(name.back()) >= 0xc0);
    }
    struct stat s;
    const bool folder = isFolder(file, s);
    const QByteArray note = "[Trash Info]\nPath=" + path.toPercentEncoding("/") + "\nDeletionDate=" + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")).toLatin1() + '\n';
    for (int n = 1; n < 100000; ++n) {
        const QByteArray now = numbered(name, n, folder), info = bin + "/info/" + now + ".trashinfo", to = bin + "/files/" + now;
        const int fd = open(info.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0 && errno == EEXIST)
            continue;
        if (fd < 0)
            return {{}, errno};
        errno = 0;
        int error = write(fd, note.constData(), note.size()) == note.size() ? 0 : errno ? errno : ENOSPC;
        if (close(fd) && !error)
            error = errno;
        if (!error && !(error = move(file, to)))
            return {to, 0};
        unlink(info.constData());
        if (error != EEXIST)
            return {{}, error};
    }
    return {{}, EEXIST};
}

Made toBin(const QByteArray &file)
{
    const QByteArray folder = file.left(qMax(qsizetype(1), file.lastIndexOf('/')));
    char real[PATH_MAX];
    struct stat here, s;
    if (lstat(file.constData(), &s) || !realpath(folder.constData(), real) || stat(real, &here))
        return {{}, errno};
    const QByteArray path = QByteArray(real) + (real[1] ? "/" : "") + file.mid(file.lastIndexOf('/') + 1);

    const QString own = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash");
    const QByteArray home = QFile::encodeName(own);
    QDir().mkpath(QFileInfo(own).path());
    mkdir(home.constData(), 0700);
    if (!stat(home.constData(), &s) && s.st_dev == here.st_dev)
        if (const Made m = intoBin(path, home, path); m.error != EXDEV)
            return m;

    // Another drive has its own, at the top: a common one that somebody has prepared for all users, or one for this user.
    QByteArray top = real;
    while (top != "/") {
        const QByteArray above = top.left(qMax(qsizetype(1), top.lastIndexOf('/')));
        if (stat(above.constData(), &s) || s.st_dev != here.st_dev)
            break;
        top = above;
    }
    const QByteArray before = top == "/" ? top : top + '/', user = QByteArray::number(getuid()), within = path.mid(before.size());
    if (isFolder(before + ".Trash", s) && s.st_mode & S_ISVTX) {
        const QByteArray bin = before + ".Trash/" + user;
        mkdir(bin.constData(), 0700);
        if (isFolder(bin, s) && s.st_uid == getuid())
            if (const Made m = intoBin(path, bin, within); !m.error)
                return m;
    }
    const QByteArray bin = before + ".Trash-" + user;
    if (mkdir(bin.constData(), 0700) && errno != EEXIST)
        return {{}, errno};
    if (!isFolder(bin, s) || s.st_uid != getuid()) // somebody else has made it
        return {{}, EACCES};
    return intoBin(path, bin, within);
}

} // namespace FileOps
