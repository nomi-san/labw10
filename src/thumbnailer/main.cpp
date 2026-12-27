// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-thumbnailer <size> <file>...: makes the small pictures of photos for the desktop and says after each one that it is done.
// It is a program of its own, so that a broken file cannot harm the taskbar, and so that the memory for large photos is given back.
#include "common/thumbs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QSaveFile>
#include <cstdio>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

static void keep(QImage picture, const QString &file, const QByteArray &of, const struct stat &s, const QSize &full)
{
    picture.setText(Thumbs::uriKey, QString::fromLatin1(Thumbs::address(of)));
    picture.setText(Thumbs::timeKey, QString::number(s.st_mtim.tv_sec));
    if (full.isValid()) {
        picture.setText(Thumbs::widthKey, QString::number(full.width()));
        picture.setText(Thumbs::heightKey, QString::number(full.height()));
    }
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly) && picture.save(&f, "PNG"))
        f.commit();
}

static QImage make(const QByteArray &file, int side, QSize *full)
{
    const int fd = open(file.constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK); // the name can contain bytes that are no text
    if (fd < 0)
        return {};
    QFile f;
    if (!f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
        return {};
    QImageReader reader(&f);
    reader.setAutoTransform(true);
    *full = reader.size();
    if (full->isValid() && reader.transformation() & QImageIOHandler::TransformationRotate90)
        full->transpose();
    const auto smaller = [side](const QSize &s) { return s.width() > side || s.height() > side ? s.scaled(side, side, Qt::KeepAspectRatio).expandedTo({1, 1}) : s; };
    if (full->isValid())
        return Thumbs::readIn(smaller(*full), reader);
    const QImage i = reader.read(); // some kinds only tell their size after reading
    *full = i.size();
    return i.isNull() ? i : i.scaled(smaller(*full), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const rlimit time{60, 60}, memory{2048ul << 20, 2048ul << 20};
    setrlimit(RLIMIT_CPU, &time);
    setrlimit(RLIMIT_AS, &memory);
    nice(10);
    umask(077); // the pictures are private
    QImageReader::setAllocationLimit(1024);
    const int side = argc > 1 ? atoi(argv[1]) : 0;
    if (side < 1 || side > 1024)
        return 2;
    for (int i = 2; i < argc; ++i) {
        const QByteArray file = QByteArray::fromPercentEncoding(argv[i]);
        struct stat s;
        if (!stat(file.constData(), &s) && S_ISREG(s.st_mode)) {
            QSize full;
            const QImage small = make(file, side, &full);
            if (small.isNull())
                keep(QImage(1, 1, QImage::Format_ARGB32), Thumbs::failure(file), file, s, {});
            else
                keep(small, Thumbs::nameOf(file, side), file, s, full);
        }
        std::printf("%d\n", i - 2);
        std::fflush(stdout);
    }
    return 0;
}
