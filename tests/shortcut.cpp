// SPDX-License-Identifier: GPL-2.0-or-later
// Checks what becomes of the text that somebody types for a new shortcut, and what is written. Everything happens in a temporary folder.
// Prints what is wrong and returns how many checks failed.
#include "../src/common/apps.h"
#include "../src/common/desktopfile.h"
#include "../src/common/filetype.h"
#include "../src/common/runnable.h"
#include "../src/common/shortcut.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

static int failed;
static void check(const char *what, const QString &is, const QString &should)
{
    if (is == should)
        return;
    ++failed;
    printf("%s:\n  %s\n  but should be\n  %s\n", what, qPrintable(is), qPrintable(should));
}

static QString home;
static void write(const QString &name, const QByteArray &text, bool executable = false)
{
    QDir().mkpath(QFileInfo(home + name).path());
    QFile f(home + name);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size())
        printf("cannot write %s\n", qPrintable(name));
    if (executable)
        f.setPermissions(f.permissions() | QFile::ExeOwner);
}
static QString to(const QString &typed)
{
    const Shortcut s = Shortcut::to(typed);
    const QString what = QStringList{QStringLiteral("nothing"), QStringLiteral("file"), QStringLiteral("command"), QStringLiteral("address")}[s.kind];
    return s.kind == Shortcut::Nothing ? what : (what + u' ' + (s.kind == Shortcut::File ? QFile::decodeName(s.file) : s.command) + QStringLiteral(" (") + s.name + (s.terminal ? QStringLiteral(", terminal)") : QStringLiteral(")"))).replace(home, QStringLiteral("~/"));
}

int main(int argc, char **argv)
{
    const QTemporaryDir dir;
    home = dir.path() + u'/';
    qputenv("HOME", dir.path().toUtf8());
    for (const char *what : {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"})
        qputenv(what, (home + QString::fromLatin1(what).toLower()).toUtf8());
    qputenv("XDG_DATA_DIRS", (home + QStringLiteral("installed:/usr/share")).toUtf8());
    qputenv("PATH", (home + QStringLiteral("bin:/usr/bin")).toUtf8());
    qputenv("FOLDER", (home + QStringLiteral("My letters")).toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    write(QStringLiteral("bin/painter"), "#!/bin/sh\n", true);
    write(QStringLiteral("bin/monitor"), "#!/bin/sh\n", true);
    write(QStringLiteral("installed/applications/org.painter.desktop"), "[Desktop Entry]\nType=Application\nName=Painter Pro\nExec=painter --new %U\nIcon=painter\n");
    write(QStringLiteral("installed/applications/monitor.desktop"), "[Desktop Entry]\nType=Application\nName=Monitor\nExec=monitor\nTerminal=true\n");
    write(QStringLiteral("My letters/To Anna.txt"), "x");
    write(QStringLiteral("My tools/run me.sh"), "#!/bin/sh\n", true);
    write(QStringLiteral("notes.txt"), "x", true);
    const QGuiApplication app(argc, argv);

    check("file", to(home + QStringLiteral("My letters/To Anna.txt")), QStringLiteral("file ~/My letters/To Anna.txt (To Anna.txt)"));
    check("in quotes", to(u'"' + home + QStringLiteral("My letters/To Anna.txt\"")), QStringLiteral("file ~/My letters/To Anna.txt (To Anna.txt)"));
    check("as an address", to(QStringLiteral("file://") + home + QStringLiteral("My%20letters")), QStringLiteral("file ~/My letters (My letters)"));
    check("in the home folder", to(QStringLiteral("  ~/My letters/ ")), QStringLiteral("file ~/My letters (My letters)"));
    check("without a path", to(QStringLiteral("My letters")), QStringLiteral("file ~/My letters (My letters)"));
    check("variable", to(QStringLiteral("$FOLDER/To Anna.txt")), QStringLiteral("file ~/My letters/To Anna.txt (To Anna.txt)"));
    check("text that is executable", to(QStringLiteral("~/notes.txt")), QStringLiteral("file ~/notes.txt (notes.txt)"));
    check("all drives", to(QStringLiteral("/")), QStringLiteral("file / (Computer)"));
    check("program", to(QStringLiteral("painter")), QStringLiteral("command painter (Painter Pro)"));
    check("with something to open", to(QStringLiteral("painter \"~/a b.png\" 100%")), QStringLiteral("command painter \"~/a b.png\" 100%% (Painter Pro)"));
    check("by the name in Start", to(QStringLiteral("painter pro")), QStringLiteral("command painter --new %U (Painter Pro)"));
    check("in a terminal", to(QStringLiteral("monitor")), QStringLiteral("command monitor (Monitor, terminal)"));
    check("a program by its path", to(home + QStringLiteral("My tools/run me.sh")), QStringLiteral("command \"~/My tools/run me.sh\" (run me.sh)"));
    check("web page", to(QStringLiteral("www.example.com/a b")), QStringLiteral("address http://www.example.com/a%20b (New Internet Shortcut)"));
    check("other address", to(QStringLiteral("https://example.com/?q=%20x")), QStringLiteral("address https://example.com/?q=%20x (New Internet Shortcut)"));
    check("nothing of that name", to(QStringLiteral("/nowhere/at all")) + u' ' + to(QStringLiteral("no-such-program")) + u' ' + to(QString()), QStringLiteral("nothing nothing nothing"));

    // what is written
    const QByteArray desk = (home + QStringLiteral("desk")).toUtf8();
    QDir().mkpath(home + QStringLiteral("desk"));
    const auto made = [&](Shortcut s, const QString &name) {
        s.name = name;
        const FileOps::Made m = s.make(desk);
        return m.error ? QString::fromLatin1(strerrorname_np(m.error)) : QString::fromUtf8(m.name);
    };
    const auto text = [&](const char *name) {
        QFile f(QString::fromUtf8(desk + '/' + name));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).replace(u'\n', u'|').replace(home, QStringLiteral("~/")) : QStringLiteral("(cannot be read)");
    };
    check("link", made(Shortcut::to(QStringLiteral("~/notes.txt")), QStringLiteral("notes.txt")), QStringLiteral("notes.txt"));
    check("which leads there", QFile::symLinkTarget(QString::fromUtf8(desk) + QStringLiteral("/notes.txt")), home + QStringLiteral("notes.txt"));
    check("one more", made(Shortcut::to(QStringLiteral("~/notes.txt")), QStringLiteral("notes.txt")), QStringLiteral("notes (2).txt"));
    check("starter", made(Shortcut::to(QStringLiteral("painter 'a b'")), QStringLiteral("Paint / draw \\ v1.2")), QStringLiteral("Paint - draw \\ v1.2.desktop"));
    check("its text", text("Paint - draw \\ v1.2.desktop"), QStringLiteral("[Desktop Entry]|Type=Application|Name=Paint / draw \\\\ v1.2|Exec=painter \"a b\"|Icon=painter|"));
    check("one more", made(Shortcut::to(QStringLiteral("painter")), QStringLiteral("Paint / draw \\ v1.2")), QStringLiteral("Paint - draw \\ v1.2 (2).desktop"));
    check("it starts without a question", Runnable::of(desk + "/Paint - draw \\ v1.2.desktop", QStringLiteral("application/x-desktop")).allowed ? QStringLiteral("yes") : QStringLiteral("no"), QStringLiteral("yes"));
    check("hidden name", made(Shortcut::to(QStringLiteral("monitor")), QStringLiteral(".hidden")), QStringLiteral("hidden.desktop"));
    check("its text", text("hidden.desktop"), QStringLiteral("[Desktop Entry]|Type=Application|Name=.hidden|Exec=monitor|Terminal=true|"));
    check("web page", made(Shortcut::to(QStringLiteral("https://example.com/")), QStringLiteral("Example")), QStringLiteral("Example.desktop"));
    check("its text", text("Example.desktop"), QStringLiteral("[Desktop Entry]|Type=Link|Name=Example|URL=https://example.com/|Icon=internet-web-browser|"));
    check("without a name", made(Shortcut::to(QStringLiteral("painter")), QStringLiteral("  ")), QStringLiteral("EINVAL"));
    check("nothing else is left", QString::number(QDir(QString::fromUtf8(desk)).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).size()), QStringLiteral("6"));

    // changing one
    write(QStringLiteral("desk/c.desktop"), "# mine\n[Desktop Entry]\nName=Old\nName[de]=Alt\nComment[de]=x\nExec = a\nNames=kept\n\n[Desktop Action a]\nName=Kept\nExec=kept\n");
    const auto change = [&](const QList<std::pair<QString, QString>> &values) { const int e = DesktopFile::change(desk + "/c.desktop", values); return e ? QString::fromLatin1(strerrorname_np(e)) : text("c.desktop"); };
    check("change", change({{QStringLiteral("Name"), QStringLiteral("New")}, {QStringLiteral("Exec"), QStringLiteral("b")}, {QStringLiteral("Comment"), QString()}, {QStringLiteral("Path"), QStringLiteral("/x")}}),
          QStringLiteral("# mine|[Desktop Entry]|Name=New|Exec=b|Names=kept|Path=/x||[Desktop Action a]|Name=Kept|Exec=kept|"));
    check("take away", change({{QStringLiteral("Path"), QString()}, {QStringLiteral("Icon"), QString()}}), QStringLiteral("# mine|[Desktop Entry]|Name=New|Exec=b|Names=kept||[Desktop Action a]|Name=Kept|Exec=kept|"));
    check("a file that is no shortcut", QString::number(DesktopFile::change((home + QStringLiteral("notes.txt")).toUtf8(), {{QStringLiteral("Name"), QStringLiteral("x")}}) == EINVAL), QStringLiteral("1"));

    // programs that get an entry among those of the user, because somebody pins them
    const auto at = [](const QString &file) { return Runnable::of(QFile::encodeName(home + file), FileType::of(QFile::encodeName(home + file)).name()); };
    const auto install = [&](const QString &file) {
        const Runnable r = at(file);
        const App *known = Shortcut::installed(r);
        const QString before = known ? known->id : QStringLiteral("unknown");
        const App *a = Shortcut::install(r);
        return before + QStringLiteral(" -> ") + (a ? (a->id + QStringLiteral(" (") + a->name + QStringLiteral(") ") + a->exec).replace(home, QStringLiteral("~/")) : QStringLiteral("nothing"));
    };
    QFile::copy(QStringLiteral("/usr/bin/true"), home + QStringLiteral("My tools/monitor"));
    QFile::copy(QStringLiteral("/usr/bin/true"), home + QStringLiteral("My tools/Nice tool"));
    check("a program that nobody has allowed", install(QStringLiteral("My tools/Nice tool")), QStringLiteral("unknown -> nothing"));
    for (const QString &file : {QStringLiteral("My tools/Nice tool"), QStringLiteral("My tools/monitor"), QStringLiteral("My tools/run me.sh")})
        at(file).allow();
    check("a script", install(QStringLiteral("My tools/run me.sh")), QStringLiteral("unknown -> nothing"));
    check("a program", install(QStringLiteral("My tools/Nice tool")), QStringLiteral("unknown -> Nice tool (Nice tool) \"~/My tools/Nice tool\""));
    check("again", install(QStringLiteral("My tools/Nice tool")), QStringLiteral("Nice tool -> Nice tool (Nice tool) \"~/My tools/Nice tool\""));
    check("with the name of an installed one", install(QStringLiteral("My tools/monitor")), QStringLiteral("unknown -> monitor (2) (monitor (2)) \"~/My tools/monitor\""));
    check("that one is still there", Apps::instance()->byId(QStringLiteral("monitor"))->exec, QStringLiteral("monitor"));
    check("an installed starter", install(QStringLiteral("installed/applications/org.painter.desktop")), QStringLiteral("org.painter -> org.painter (Painter Pro) painter --new %U"));
    write(QStringLiteral("desk/org.painter.desktop"), "[Desktop Entry]\nType=Application\nName=Painter for me\nExec=painter --mine\n");
    at(QStringLiteral("desk/org.painter.desktop")).allow();
    check("a changed copy", install(QStringLiteral("desk/org.painter.desktop")), QStringLiteral("unknown -> org.painter (2) (Painter for me) painter --mine"));
    check("again", install(QStringLiteral("desk/org.painter.desktop")), QStringLiteral("org.painter (2) -> org.painter (2) (Painter for me) painter --mine"));
    check("the installed one is still there", Apps::instance()->byId(QStringLiteral("org.painter"))->exec, QStringLiteral("painter --new %U"));

    printf(failed ? "%d failed\n" : "all right\n", failed);
    return failed;
}
