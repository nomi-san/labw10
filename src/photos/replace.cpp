// SPDX-License-Identifier: GPL-2.0-or-later
#include "replace.h"

#include <QList>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

static void copyNotes(const char *from, int to)
{
    QByteArray names(4096, 0);
    names.truncate(qMax<ssize_t>(0, listxattr(from, names.data(), size_t(names.size()))));
    for (const QByteArray &name : names.split('\0')) {
        if (!name.startsWith("user."))
            continue;
        QByteArray value(65536, 0);
        if (const ssize_t n = getxattr(from, name.constData(), value.data(), size_t(value.size())); n >= 0)
            (void)!fsetxattr(to, name.constData(), value.constData(), size_t(n), 0);
    }
}

int replaceFile(const QByteArray &file, const QByteArray &content)
{
    QByteArray target = file;
    if (char *real = realpath(file.constData(), nullptr)) {
        target = real;
        free(real);
    }
    struct stat old{};
    const bool there = !stat(target.constData(), &old);
    if (there && access(target.constData(), W_OK)) // Its name could be given to another file all the same.
        return errno;

    static std::atomic<int> count = 0;
    const QByteArray next = target.left(target.lastIndexOf('/') + 1) + ".labw10-" + QByteArray::number(getpid()) + '-' + QByteArray::number(++count);
    const int fd = open(next.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (fd < 0)
        return errno;
    int error = 0;
    for (qsizetype at = 0; at < content.size() && !error;) {
        const ssize_t n = write(fd, content.constData() + at, size_t(content.size() - at));
        if (n > 0)
            at += n;
        else if (!n || errno != EINTR)
            error = n ? errno : ENOSPC;
    }
    if (there && !error) {
        (void)!fchown(fd, old.st_uid, old.st_gid); // before the permissions, because it takes some of them away
        (void)!fchmod(fd, old.st_mode & 07777);
        copyNotes(target.constData(), fd);
    }
    if (!error && fsync(fd))
        error = errno;
    if (close(fd) && !error)
        error = errno;
    if (!error && rename(next.constData(), target.constData()))
        error = errno;
    if (error)
        unlink(next.constData());
    return error;
}
