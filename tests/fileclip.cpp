// SPDX-License-Identifier: GPL-2.0-or-later
// Files on the clipboard
#include "common/fileclip.h"

#include <QCoreApplication>
#include <QMimeData>
#include <QSysInfo>
#include <QUrl>
#include <cstdio>
#include <memory>

static int bad = 0;
static void check(bool ok, const char *what)
{
    if (!ok) {
        ++bad;
        std::printf("WRONG: %s\n", what);
    }
}

int main(int argc, char **argv)
{
    using namespace FileClip;
    QCoreApplication app(argc, argv);

    check(fileOf("file:///home/a%20b") == "/home/a b", "a plain address");
    check(fileOf("file:/home/x") == "/home/x" && fileOf("FILE://localhost/home/x") == "/home/x", "other ways to write it");
    check(fileOf("file://" + QSysInfo::machineHostName().toUtf8() + "/x") == "/x", "with the name of this computer");
    check(fileOf("file://elsewhere/x").isEmpty() && fileOf("file://elsewhere").isEmpty() && fileOf("file:").isEmpty(), "on another computer");
    check(fileOf("https://example.org/x").isEmpty() && fileOf("/home/x").isEmpty() && fileOf("").isEmpty(), "no file");
    check(fileOf("file:///dir/") == "/dir" && fileOf("file:///") == "/", "a folder with a line at its end");
    check(fileOf("file:///a%00b").isEmpty(), "no names with a zero");
    for (const QByteArray &name : {QByteArray("/a/b c"), QByteArray("/a/\xff\xfe%20#?;"), QByteArray("/a/\n\r\t"), QByteArray("/\xe1\xba\xa3nh")})
        check(fileOf(addressOf(name)) == name, "there and back");

    const Files two{{addressOf("/a/b c.txt"), addressOf("/a/\xff,\n")}, true};
    std::unique_ptr<QMimeData> d(data(two));
    check(holds(d.get()) && read(d.get()).cut && read(d.get()).addresses == two.addresses, "our own, cut");
    check(d->urls().size() == 2 && d->urls().first() == QUrl::fromLocalFile(QStringLiteral("/a/b c.txt")), "as Qt programs read it");
    check(d->data(QStringLiteral("application/x-kde-cutselection")) == "1" && d->text().startsWith(QStringLiteral("/a/b c.txt\n")), "as KDE reads it, and as text");
    d.reset(data({two.addresses, false}));
    check(!read(d.get()).cut && read(d.get()).addresses == two.addresses, "our own, copied");
    d->removeFormat(QStringLiteral("x-special/gnome-copied-files"));
    check(!read(d.get()).cut && read(d.get()).addresses == two.addresses, "without GNOME's way");

    QMimeData dolphin;
    dolphin.setData(QStringLiteral("text/uri-list"), "file:///a\r\nfile:///b\r\n");
    check(holds(&dolphin) && !read(&dolphin).cut && read(&dolphin).addresses == QByteArrayList{"file:///a", "file:///b"}, "copied in Dolphin");
    dolphin.setData(QStringLiteral("application/x-kde-cutselection"), "1");
    check(read(&dolphin).cut, "cut in Dolphin");

    QMimeData nautilus;
    nautilus.setData(QStringLiteral("x-special/gnome-copied-files"), QByteArray("cut\nfile:///a\ntrash:///b\nfile:///a\n\0", 36));
    check(read(&nautilus).cut && read(&nautilus).addresses == QByteArrayList{"file:///a", "trash:///b"}, "cut in Nautilus, each one once");
    nautilus.setData(QStringLiteral("x-special/gnome-copied-files"), "rubbish\nfile:///a");
    check(read(&nautilus).addresses.isEmpty(), "what nobody understands");
    nautilus.setData(QStringLiteral("text/uri-list"), "# a remark\nfile:///c");
    check(read(&nautilus).addresses == QByteArrayList{"file:///c"}, "then the other way counts, without remarks");

    QMimeData text;
    text.setText(QStringLiteral("file:///a"));
    check(!holds(&text) && read(&text).addresses.isEmpty() && !holds(nullptr) && read(nullptr).addresses.isEmpty(), "only text, or nothing");
    std::puts(bad ? "NOT all right" : "all right");
    return bad;
}
