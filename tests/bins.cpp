// SPDX-License-Identifier: GPL-2.0-or-later
// The Recycle Bin at home, and the names that GNOME gives to what is in it
#include "common/bins.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static int bad = 0;
static void check(bool ok, const char *what)
{
    if (!ok) {
        ++bad;
        std::printf("WRONG: %s\n", what);
    }
}
static void put(const QByteArray &file) { close(open(file.constData(), O_CREAT | O_WRONLY, 0600)); }
static bool isThere(const QByteArray &file) { struct stat s; return !lstat(file.constData(), &s); }

int main(int argc, char **argv)
{
    QTemporaryDir dir;
    const QByteArray d = QFile::encodeName(dir.path()), bin = d + "/Trash/", user = QByteArray::number(getuid());
    qputenv("XDG_DATA_HOME", d);
    QCoreApplication app(argc, argv);

    check(Bins::isBin(bin + "files") && Bins::isBin("/media/usb/.Trash-" + user + "/files") && Bins::isBin("/media/usb/.Trash/" + user + "/files"), "the bins");
    check(!Bins::isBin("/home/anna/files") && !Bins::isBin(bin) && !Bins::isBin("/media/usb/.Trash-9" + user + "/files") && !Bins::isBin("/x/Trash/files"), "other folders");

    check(Bins::fileOf("trash:///Notes%20(2).txt") == bin + "files/Notes (2).txt", "in the bin at home");
    check(Bins::fileOf("trash:///Letters/a%2Fb/c.txt") == bin + "files/Letters/a/b/c.txt", "in a folder there");
    check(Bins::fileOf("trash:///%60%5Cname") == bin + "files/\\name" && Bins::fileOf("trash:///%60%60x") == bin + "files/`x", "strange first letters");
    check(Bins::fileOf("trash:///%5Cmedia%5Cusb%5C.Trash-" + user + "%5Cfiles%5Ca%60%5Cb%60%60.txt") == "/media/usb/.Trash-" + user + "/files/a\\b`.txt", "in the bin of another drive");
    check(Bins::fileOf("trash:///%5Cetc%5Cpasswd").isEmpty() && Bins::fileOf("trash:///").isEmpty(), "in no bin at all");

    for (const char *f : {"/Trash", "/Trash/files", "/Trash/info", "/files", "/info"})
        mkdir((d + f).constData(), 0700);
    for (const char *f : {"/Trash/files/a", "/Trash/info/a.trashinfo", "/Trash/info/b.trashinfo", "/Trash/directorysizes", "/info/c.trashinfo", "/directorysizes"})
        put(d + f);
    check(Bins::all().contains(bin + "files/a"), "what is there");
    Bins::forget({bin + "files/a", bin + "files/b", d + "/files/c"});
    check(isThere(bin + "info/a.trashinfo") && !isThere(bin + "info/b.trashinfo") && !isThere(bin + "directorysizes"), "only what is gone gets forgotten");
    check(isThere(d + "/info/c.trashinfo") && isThere(d + "/directorysizes"), "nothing beside other folders with this name");
    std::puts(bad ? "NOT all right" : "all right");
    return bad;
}
