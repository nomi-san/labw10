// SPDX-License-Identifier: GPL-2.0-or-later
// Checks which files run when they are opened, which of them ask first, and that they really start. Everything happens in a temporary
// folder. Prints what is wrong and returns how many checks failed.
#include "../src/common/filetype.h"
#include "../src/common/runnable.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QThread>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

static int failed;
static void check(const char *what, const QByteArray &is, const QByteArray &should)
{
    if (is == should)
        return;
    ++failed;
    printf("%s:\n  %s\n  but should be\n  %s\n", what, is.constData(), should.constData());
}

static QByteArray home; // with "/" at its end
static QByteArray write(const QByteArray &name, const QByteArray &text, int mode = 0644)
{
    const QByteArray file = home + name;
    QDir().mkpath(QFile::decodeName(file.left(file.lastIndexOf('/'))));
    QFile f;
    if (FILE *to = fopen(file.constData(), "wb"); !to || !f.open(to, QIODevice::WriteOnly, QFile::AutoCloseHandle) || f.write(text) != text.size())
        printf("cannot write %s\n", name.constData());
    f.close();
    chmod(file.constData(), mode);
    return file;
}
static QByteArray read(const char *name)
{
    QFile f(QFile::decodeName(home + name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(cannot be read)");
}
static Runnable at(const QByteArray &file) { return Runnable::of(file, FileType::of(file).name()); }
static QByteArray say(const Runnable &r) { return QByteArrayList{"document", "program", "script", "starter", "place", "guest"}[r.kind] + (r.allowed ? " runs" : " asks"); }
static QByteArray say(const QByteArray &file) { return say(at(file)); }
static QByteArray both(const QByteArray &first, const std::function<QByteArray()> &then) { return first + ", " + then(); } // in this order

// What a sample has written when it was started
static QByteArray told()
{
    for (int i = 0; i < 150 && !QFile::exists(QFile::decodeName(home + "told")); ++i)
        QThread::msleep(20);
    const QByteArray text = read("told");
    unlink((home + "told").constData());
    return QByteArray(text).replace(home, "~/");
}

int main(int argc, char **argv)
{
    const QTemporaryDir dir;
    home = QFile::encodeName(dir.path()) + '/';
    for (const char *what : {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"})
        qputenv(what, home + QByteArray(what).toLower());
    qputenv("XDG_DATA_DIRS", home + "nowhere:" + home + "installed:/usr/share");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    const QGuiApplication app(argc, argv);

    const auto from = [](const char *file) { QFile f(QString::fromLatin1(file)); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
    const QByteArray elf = from("/usr/bin/true"), hello = "#!/bin/sh\necho hello > '" + home + "told.new'; mv '" + home + "told.new' '" + home + "told'\n";
    check("the sample is a program", elf.left(4), "\177ELF");

    // documents, also on drives where every file is executable
    check("text", say(write("a/notes.txt", hello, 0755)), "document runs");
    check("picture", say(write("a/photo.jpg", elf, 0755)), "document runs");
    check("web page", say(write("a/page.html", hello, 0755)), "document runs");
    check("script that is not executable", say(write("a/no.sh", hello)), "document runs");
    check("library", say(write("a/libsample.so.6", elf, 0755)), "document runs");
    check("folder", say(home + "a"), "document runs");
    check("nothing", say(home + "a/nothing"), "document runs");

    check("script", say(write("a/yes.sh", hello, 0755)), "script asks");
    check("script without its first line", say(write("a/plain.sh", "echo plain > '" + home + "told'\n", 0755)), "script asks");
    check("script without an extension", say(write("a/configure", hello, 0755)), "script asks");
    check("python", say(write("a/x.py", "#!/usr/bin/env python3\n", 0755)), "script asks");
    check("program", say(write("a/tool", elf, 0755)), "program asks");
    check("program that is not executable yet", say(write("a/fresh", elf)), "program asks");
    check("windows program", say(write("a/setup.exe", "MZ")), "guest asks");
    check("program of the system", say(QByteArray("/usr/bin/true")), "program runs");
    check("link to it", symlink("/usr/bin/true", (home + "a/link").constData()) ? "?" : say(home + "a/link"), "program runs");
    check("link that looks like a picture", symlink((home + "a/tool").constData(), (home + "a/me.png").constData()) ? "?" : say(home + "a/me.png"), "program asks");

    const QByteArray starter = "[Desktop Entry]\nType=Application\nName=Sample\nExec=sh -c \"echo \\\\\"$1\\\\\" \\\\\"$PWD\\\\\" > " + home + "told.new; mv " + home + "told.new " + home + "told\" - %k\nPath=" + home + "a\n";
    check("starter", say(write("a/s.desktop", starter)), "starter asks");
    check("place", say(write("a/p.desktop", "[Desktop Entry]\nType=Link\nName=Web\nURL=https://example.com/\n")), "place runs");
    check("strange place", say(write("a/q.desktop", "[Desktop Entry]\nType=Link\nName=Web\nURL=own-program:do/this\n")), "place asks");
    write("installed/applications/known.desktop", starter);
    check("copy of an installed one", say(write("a/known.desktop", starter)), "starter runs");
    check("its id", at(home + "a/known.desktop").installed.toUtf8() + ' ' + at(home + "installed/applications/known.desktop").installed.toUtf8(), "known known");
    check("changed copy", say(write("a/known.desktop", starter + "Comment=x\n")), "starter asks");
    check("another name", say(write("a/other.desktop", starter)), "starter asks");

    // allowed
    const auto allow = [](const QByteArray &file) { Runnable r = at(file); r.allow(); return both(say(r), [&file] { return "then " + say(file); }); };
    check("allowed script", allow(home + "a/yes.sh"), "script runs, then script runs");
    check("allowed program", allow(home + "a/fresh"), "program runs, then program runs");
    check("it is executable now", access((home + "a/fresh").constData(), X_OK) ? "no" : "yes", "yes");
    check("the others still ask", say(home + "a/tool") + ", " + say(home + "a/configure"), "program asks, script asks");
    check("allowed starter", allow(home + "a/s.desktop"), "starter runs, then starter runs");
    check("allowed twice", both(allow(home + "a/yes.sh"), [] { return QByteArray::number(read("xdg_state_home/labw10/allowed").count("yes.sh")); }), "script runs, then script runs, 1");
    check("changed script", say(write("a/yes.sh", hello + "#\n", 0755)), "script asks");
    check("changed starter", say(write("a/s.desktop", starter + "#\n")), "starter asks");

    // other names
    allow(home + "a/yes.sh"), allow(home + "a/s.desktop"), allow(home + "a/tool");
    const auto name = [](const char *file, const char *to) { const int error = Runnable::setName(home + file, FileType::of(home + file).name(), QString::fromUtf8(to)); return error ? QByteArray(strerrorname_np(error)) : QByteArray("done"); };
    check("renamed script", both(name("a/yes.sh", "Übung 1.sh"), [] { return say(home + "a/Übung 1.sh"); }), "done, script runs");
    check("renamed program", both(name("a/tool", "tool 2"), [] { return say(home + "a/tool 2"); }), "done, program runs");
    check("renamed starter", both(name("a/s.desktop", "Other"), [] { const Runnable r = at(home + "a/s.desktop"); return r.name.toUtf8() + ", " + say(r); }), "done, Other, starter runs");
    check("renamed one that asks", both(name("a/configure", "configure 2"), [] { return say(home + "a/configure 2"); }), "done, script asks");
    check("taken name", both(name("a/tool 2", "configure 2"), [] { return say(home + "a/tool 2"); }), "EEXIST, program runs");
    check("renamed by another program", rename((home + "a/tool 2").constData(), (home + "a/tool 3").constData()) ? "?" : say(home + "a/tool 3"), "program asks");

    // they really start
    const auto start = [](const char *file) { return at(home + file).start() ? told() : QByteArray("does not start"); };
    qputenv("PATH", home + "bin:" + qgetenv("PATH"));
    write("bin/qterminal", "#!/bin/sh\nshift; first=$1; shift; exec $first \"$@\"\n", 0755); // splits the first word, like the real one
    check("starter", start("a/s.desktop"), "~/a/s.desktop ~/a\n");
    check("script", start("a/Übung 1.sh"), "hello\n");
    check("script without its first line", start("a/plain.sh"), "plain\n");
    check("name that is no text", both(say(write("a/no \xff\xe9 text.sh", hello, 0755)), [&] { return start("a/no \xff\xe9 text.sh"); }), "script asks, hello\n");
    write("a/lost.py", "#!/usr/bin/env nothing-of-that-name -x\n", 0755);
    check("missing program", start("a/lost.py") + ", " + at(home + "a/lost.py").missing.toUtf8(), "does not start, nothing-of-that-name");
    write("a/other processor", QByteArray(elf).replace(18, 2, "\x01\x02"), 0755);
    check("program for another processor", say(home + "a/other processor") + ", " + (at(home + "a/other processor").start() ? "starts" : "does not start"), "program asks, does not start");
    check("program", at(home + "a/fresh").start() ? "starts" : "does not start", "starts");

    // with files that are dropped on them
    const QByteArray show = "#!/bin/sh\nprintf '<%s>' \"$@\" > '" + home + "told.new'; mv '" + home + "told.new' '" + home + "told'\n";
    const auto with = [](const QByteArray &file) { return at(file).start({home + "a/two  words.txt", home + "a/it's \"so\" $HOME.txt"}) ? told() : QByteArray("does not start"); };
    const QByteArray names = "<~/a/two  words.txt><~/a/it's \"so\" $HOME.txt>";
    check("files for a script", with(write("a/Show \"them\".sh", show, 0755)), names);
    write("bin/show", show, 0755);
    check("files for a starter", with(write("a/f.desktop", "[Desktop Entry]\nType=Application\nName=Show\nExec=show %F\n")), names);
    check("in a terminal", with(write("a/f2.desktop", "[Desktop Entry]\nType=Application\nName=Show\nExec=show %F\nTerminal=true\n")), names);
    const auto takes = [](const QByteArray &file) { return at(file).takesFiles() ? "takes files" : "takes nothing"; };
    check("starter that takes addresses", takes(write("a/f3.desktop", "[Desktop Entry]\nType=Application\nName=Show\nExec=show --new %U\n")), "takes files");
    check("starter that takes nothing", takes(write("a/f4.desktop", "[Desktop Entry]\nType=Application\nName=Show\nExec=show 100%%f %i\n")), "takes nothing");
    check("a document", takes(home + "a/notes.txt"), "takes nothing");
    check("a program", takes(home + "a/fresh"), "takes files");
    check("a script that lacks its program", takes(home + "a/lost.py"), "takes nothing");

    unlink((home + "a/no \xff\xe9 text.sh").constData()); // Qt cannot remove it
    printf(failed ? "%d failed\n" : "all right\n", failed);
    return failed;
}
