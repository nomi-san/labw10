// SPDX-License-Identifier: GPL-2.0-or-later
#include "fileops.h"

#include <QMimeDatabase>
#include <functional>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace FileOps {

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
    return number < 2 ? name : QString(name).insert(stem(name, folder), QStringLiteral(" (%1)").arg(number));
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
        for (ssize_t done = 0; done < n;) {
            const ssize_t w = write(to, data + done, n - done);
            if (w < 0 && errno != EINTR)
                return errno;
            done += qMax(ssize_t(0), w);
        }
    }
}

Made makeFile(const QByteArray &folder, const QString &name, const QByteArray &like)
{
    const int from = like.isEmpty() ? -1 : open(like.constData(), O_RDONLY | O_CLOEXEC);
    if (!like.isEmpty() && from < 0)
        return {{}, errno};
    int to = -1;
    Made made = make(name, false, [&](const QByteArray &n) { return (to = open((folder + '/' + n).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666)) < 0 ? -1 : 0; });
    if (from >= 0) {
        if (!made.error)
            made.error = fill(from, to);
        close(from);
    }
    if (to >= 0) {
        if (close(to) && !made.error)
            made.error = errno;
        if (made.error) // half a file is of no use
            unlink((folder + '/' + made.name).constData());
    }
    return made;
}

int setName(const QByteArray &file, const QByteArray &name)
{
    const QByteArray to = file.left(file.lastIndexOf('/') + 1) + name;
    if (to == file)
        return 0;
    if (!renameat2(AT_FDCWD, file.constData(), AT_FDCWD, to.constData(), RENAME_NOREPLACE))
        return 0;
    const int error = errno;
    struct stat a, b;
    if (error == EEXIST && !lstat(file.constData(), &a) && !lstat(to.constData(), &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_nlink == 1)
        return ::rename(file.constData(), to.constData()) ? errno : 0; // only capital letters change, on a drive that does not tell them apart
    if (error != EINVAL && error != ENOSYS)
        return error;
    // Some drives cannot promise that nothing is replaced, so look first.
    if (!lstat(to.constData(), &b))
        return EEXIST;
    if (errno != ENOENT)
        return errno;
    return ::rename(file.constData(), to.constData()) ? errno : 0;
}

} // namespace FileOps
