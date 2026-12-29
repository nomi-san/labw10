// SPDX-License-Identifier: GPL-2.0-or-later
#include "pipes.h"

#include <QBuffer>
#include <QImage>
#include <QImageWriter>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace Pipes {

QByteArray png(const QImage &picture)
{
    QBuffer b;
    b.open(QIODevice::WriteOnly);
    QImageWriter w(&b, "png");
    w.setCompression(20); // The best compression takes ten times as long for a tenth less.
    w.write(picture);
    return b.data();
}

static bool waitFor(int fd, short what, int seconds)
{
    pollfd p{fd, what, 0};
    return poll(&p, 1, seconds * 1000) > 0 && !(p.revents & POLLNVAL) && p.revents & (what | POLLHUP);
}

bool write(int fd, const QByteArray &data)
{
    sigset_t pipe;
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe, nullptr); // The other program may stop reading at any time.
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    qsizetype at = 0;
    while (at < data.size() && waitFor(fd, POLLOUT, 10)) {
        const ssize_t n = ::write(fd, data.constData() + at, size_t(data.size() - at));
        if (n < 0 && errno != EAGAIN && errno != EINTR)
            break;
        at += qMax<ssize_t>(n, 0);
    }
    close(fd);
    return at == data.size();
}

QByteArray read(int fd)
{
    static constexpr qsizetype most = 1 << 30;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    QByteArray all, part(1 << 18, Qt::Uninitialized);
    while (all.size() < most && waitFor(fd, POLLIN, 30)) { // A large picture takes some seconds to pack on a slow computer.
        const ssize_t n = ::read(fd, part.data(), size_t(part.size()));
        if (!n || (n < 0 && errno != EAGAIN && errno != EINTR))
            break;
        all.append(part.constData(), qMax<ssize_t>(n, 0));
    }
    close(fd);
    return all;
}

bool isWhole(const QByteArray &png) { return png.startsWith("\x89PNG\r\n\x1a\n") && png.endsWith(QByteArrayView("IEND\xae\x42\x60\x82", 8)); }

} // namespace Pipes
