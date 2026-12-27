// SPDX-License-Identifier: GPL-2.0-or-later
// What can be taken back
#include "common/undo.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

static int bad = 0;
static void check(bool ok, const char *what)
{
    if (!ok) {
        ++bad;
        std::printf("WRONG: %s\n", what);
    }
}
static void put(const QByteArray &file) // Its name need not be valid text.
{
    close(open(file.constData(), O_CREAT | O_WRONLY, 0600));
}

int main(int argc, char **argv)
{
    QTemporaryDir dir;
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(dir.path()));
    QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QCoreApplication app(argc, argv);
    const QByteArray d = QFile::encodeName(dir.path()) + '/';
    check(!Undo::last() && !Undo::take(), "nothing at the start");
    Undo::add(Undo::Copy, {});
    check(!Undo::last(), "nothing was done");

    put(d + "a b%20\n.txt");
    put(d + "c.txt");
    put(d + "d\xff.txt");
    Undo::add(Undo::Rename, {{"old name", d + "a b%20\n.txt"}});
    Undo::add(Undo::Move, {{"/from/c.txt", d + "c.txt"}, {"/from/gone.txt", d + "gone.txt"}, {"/from/d", d + "d\xff.txt"}});
    Undo::add(Undo::New, {{{}, d + "gone.txt"}});
    check(Undo::last() == Undo::Move, "what is no longer there does not count");
    const auto moved = Undo::take();
    check(moved && moved->first == Undo::Move && moved->second.size() == 2 && moved->second[0].from == "/from/c.txt" && moved->second[1].to == d + "d\xff.txt", "the newest one comes first, without what is gone");
    const auto renamed = Undo::take();
    check(renamed && renamed->first == Undo::Rename && renamed->second.size() == 1 && renamed->second[0].from == "old name" && renamed->second[0].to == d + "a b%20\n.txt", "names with any letters");
    check(!Undo::take(), "each one only once");

    for (int n = 0; n < 200; ++n)
        Undo::add(n % 2 ? Undo::Copy : Undo::Bin, {{QByteArray::number(n), d + "c.txt"}});
    int count = 0;
    bool right = true;
    while (const auto t = Undo::take()) {
        right &= t->second[0].from == QByteArray::number(199 - count) && t->first == (count % 2 ? Undo::Bin : Undo::Copy);
        ++count;
    }
    check(right && count >= 50 && count < 60, "many in the right order, but not without an end");
    unlink((d + "d\xff.txt").constData()); // Qt cannot do that.
    std::puts(bad ? "NOT all right" : "all right");
    return bad;
}
