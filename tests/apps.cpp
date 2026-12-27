// SPDX-License-Identifier: GPL-2.0-or-later
// Checks how command lines of .desktop files are read, which program opens a kind of file, and whether files with odd names reach it.
// Everything happens in a temporary folder. Prints what is wrong and returns how many checks failed.
#include "../src/common/apps.h"
#include "../src/common/desktopfile.h"
#include "../src/common/mimeapps.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

static int failed;
static void check(const char *what, const QString &is, const QString &should)
{
    if (is == should)
        return;
    ++failed;
    printf("%s:\n  %s\n  but should be\n  %s\n", what, qPrintable(is), qPrintable(should));
}

static QDir home;
static void write(const QString &name, const QByteArray &text)
{
    home.mkpath(QFileInfo(home.filePath(name)).path());
    QFile f(home.filePath(name));
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size())
        printf("cannot write %s\n", qPrintable(name));
}
static void program(const QByteArray &id, const QByteArray &exec, const QByteArray &opens, const QByteArray &more = {}, const char *folder = "data")
{
    write(QString::fromLatin1(folder) + QStringLiteral("/applications/") + QString::fromLatin1(id) + QStringLiteral(".desktop"),
          "[Desktop Entry]\nType=Application\nName=" + id.toUpper() + "\nExec=" + exec + "\nMimeType=" + opens + "\n" + more);
}

static QString split(const char *exec) { return DesktopFile::splitCommand(QString::fromUtf8(exec)).join(u'|'); }
static QString names(const QList<const App *> &apps)
{
    QStringList l;
    for (const App *a : apps)
        l << a->id;
    return l.join(u' ');
}
static QString usual(const char *type)
{
    const App *a = MimeApps::usual(QString::fromLatin1(type));
    return a ? a->id : QStringLiteral("-");
}
static QString all(const char *type) { return names(MimeApps::all(QString::fromLatin1(type))); }

// What the test program has been started with
static QByteArray told(int starts)
{
    QByteArray text;
    for (int i = 0; i < 100; ++i) {
        QFile f(home.filePath(QStringLiteral("told")));
        if (f.open(QIODevice::ReadOnly) && (text = f.readAll()).count("end\n") == starts)
            break;
        QThread::msleep(20);
    }
    QFile::remove(home.filePath(QStringLiteral("told")));
    return text;
}

int main(int argc, char **argv)
{
    const QTemporaryDir dir;
    home.setPath(dir.path());
    qputenv("XDG_CONFIG_HOME", home.filePath(QStringLiteral("config")).toUtf8());
    qputenv("XDG_CONFIG_DIRS", home.filePath(QStringLiteral("etc")).toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath(QStringLiteral("own")).toUtf8());
    qputenv("XDG_DATA_DIRS", home.filePath(QStringLiteral("first")).toUtf8() + ':' + home.filePath(QStringLiteral("data")).toUtf8());
    qputenv("XDG_STATE_HOME", home.filePath(QStringLiteral("state")).toUtf8());
    qputenv("XDG_CURRENT_DESKTOP", "labw10:wlroots");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    home.mkpath(QStringLiteral("data"));
    QFile::link(QStringLiteral("/usr/share/mime"), home.filePath(QStringLiteral("data/mime"))); // the kinds of files, but not the programs
    const QByteArray tell = home.filePath(QStringLiteral("tell")).toUtf8();
    write(QStringLiteral("tell"), "#!/bin/sh\n{ for a; do printf '%s\\n' \"<$a>\"; done; echo end; } >> \"$(dirname \"$0\")/told\"\n");
    QFile::setPermissions(QString::fromUtf8(tell), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    write(QStringLiteral("tell-drawing"), "#!/bin/sh\nprintf '%s\\nend\\n' \"${GSK_RENDERER-nothing}\" >> \"$(dirname \"$0\")/told\"\n");
    QFile::setPermissions(home.filePath(QStringLiteral("tell-drawing")), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

    check("plain", split("firefox --new-window  %u"), QStringLiteral("firefox|--new-window|%u"));
    check("quotes", split("\"/opt/My App/run\" --title=\"a b\" '' 'c \"d'"), QStringLiteral("/opt/My App/run|--title=a b||c \"d"));
    check("backslash in quotes", split("sh -c \"echo \\\\\"hi\\\\\" \\\\$HOME \\\\\\\\ x\""), QStringLiteral("sh|-c|echo \"hi\" $HOME \\ x"));
    check("Wine", split("env WINEPREFIX=\"/home/a b/.wine\" wine C:\\\\\\\\windows\\\\\\\\start.exe /Unix /x/Some\\\\ App.lnk"),
          QStringLiteral("env|WINEPREFIX=/home/a b/.wine|wine|C:\\windows\\start.exe|/Unix|/x/Some App.lnk"));
    check("an end in quotes", split("a \"b c"), QStringLiteral("a|b c"));
    check("nothing", split("  "), QString());

    program("text", tell + " %F", "text/plain;");
    program("photos", tell + " %U", "image/png;image/jpeg;");
    program("paint", tell + " --file=%f", "image/png;", "NoDisplay=true\n");
    program("zipper", tell + " %u", "application/zip;", {}, "first");
    program("gone", tell + " %f", "image/png;", "Hidden=true\n");
    program("missing", "/nowhere/program %f", "image/png;text/html;");
    program("other", tell + " %f", "image/png;", "OnlyShowIn=GNOME;\n");
    program("silent", tell, "application/pdf;");
    program("twice", tell + " %f", "text/csv;");
    program("gtk", home.filePath(QStringLiteral("tell-drawing")).toUtf8(), "x-test/none;");
    program("twice2", tell + " %f", "text/csv;", "NoDisplay=true\n");
    write(QStringLiteral("data/applications/twice2.desktop"), "[Desktop Entry]\nType=Application\nName=TWICE\nExec=" + tell + " %f\nMimeType=text/csv;\nNoDisplay=true\n");
    QGuiApplication app(argc, argv);
    Apps::instance();

    check("made for it", usual("application/pdf"), QStringLiteral("silent"));
    check("a more general type", usual("text/x-python"), QStringLiteral("text"));
    check("nobody", usual("audio/mpeg"), QStringLiteral("-"));
    check("only a program that is missing", usual("text/html"), QStringLiteral("text"));
    check("shell script", usual("application/x-shellscript"), QStringLiteral("text"));
    check("other code", usual("text/javascript") + usual("text/x-csrc") + usual("text/x-c++hdr"), QStringLiteral("texttexttext"));
    check("not the archive program", usual("application/epub+zip"), QStringLiteral("-"));
    check("but it is offered", all("application/epub+zip"), QStringLiteral("zipper"));
    check("all for a picture", all("image/png"), QStringLiteral("other paint photos"));
    check("the same program once", all("text/csv"), QStringLiteral("twice text"));
    write(QStringLiteral("data/applications/mimeinfo.cache"), "[MIME Cache]\nimage/png=photos.desktop;paint.desktop;\nimage/pngx=text.desktop;\ntext/plain=text.desktop;\n");
    check("the list of the system", all("image/png"), QStringLiteral("photos paint"));
    write(QStringLiteral("first/applications/mimeapps.list"), "[Default Applications]\nimage/png=missing.desktop;paint.desktop;\n");
    check("named by the system", usual("image/png"), QStringLiteral("paint"));
    write(QStringLiteral("data/applications/labw10-mimeapps.list"), "[Default Applications]\ntext/plain=zipper.desktop\n");
    check("named for this desktop", usual("text/plain"), QStringLiteral("zipper"));
    write(QStringLiteral("config/mimeapps.list"), "# mine\n[Added Associations]\nimage/png=text.desktop;\n\n[Removed Associations]\nimage/png=photos.desktop;\n");
    check("added and removed by the user", all("image/png"), QStringLiteral("paint text"));

    for (const QStringList &parts : {QStringList{QStringLiteral("a"), QStringLiteral("b c"), QString()}, {QStringLiteral("100% $HOME `x` \"q\" 'r' \\ \\n"), QStringLiteral("~;|&"), QStringLiteral("line\nbreak\ttab")}, {QStringLiteral("/opt/Ü b/x"), QStringLiteral("a=b")}})
        check("quoted and read again", DesktopFile::splitCommand(DesktopFile::joinCommand(parts)).join(u'|').replace(QStringLiteral("%%"), QStringLiteral("%")), parts.join(u'|'));
    check("quoted", DesktopFile::joinCommand({QStringLiteral("a/b"), QStringLiteral("c d"), QStringLiteral("$x"), QStringLiteral("5%")}), QStringLiteral("a/b \"c d\" \"\\\\$x\" 5%%"));

    MimeApps::setUsual(QStringLiteral("image/png"), Apps::instance()->byId(QStringLiteral("photos")));
    MimeApps::setUsual(QStringLiteral("text/plain"), Apps::instance()->byId(QStringLiteral("text")));
    MimeApps::setUsual(QStringLiteral("text/plain"), Apps::instance()->byId(QStringLiteral("photos")));
    check("chosen", usual("image/png") + u' ' + usual("text/plain") + u' ' + all("image/png"), QStringLiteral("photos photos photos text paint"));
    QFile list(home.filePath(QStringLiteral("config/mimeapps.list")));
    check("the list of the user", list.open(QIODevice::ReadOnly) ? QString::fromUtf8(list.readAll()).replace(u'\n', u'~') : QString(),
          QStringLiteral("# mine~[Added Associations]~text/plain=photos.desktop;~image/png=photos.desktop;text.desktop;~~[Removed Associations]~~[Default Applications]~text/plain=photos.desktop;~image/png=photos.desktop;~"));

    list.close();
    MimeApps::add(QStringLiteral("image/png"), Apps::instance()->byId(QStringLiteral("silent")));
    check("one more program for it", usual("image/png") + u' ' + all("image/png"), QStringLiteral("photos photos text silent paint"));

    const auto open = [&](const char *id, const QByteArrayList &files, int starts) {
        Apps::open(Apps::instance()->byId(QString::fromLatin1(id)), files);
        return QString::fromLatin1(told(starts)).replace(u'\n', u' ');
    };
    const QByteArray odd = "/a/no text \xff\xe9 %f $(x) 'q' \"d\" \\n", normal = "/a/\xc3\x9c b.png";
    check("several at once", open("text", {"/a/1", "/a/2 3"}, 1), QStringLiteral("</a/1> </a/2 3> end "));
    check("as addresses", open("photos", {normal, "/a/#?%.png"}, 1), QStringLiteral("<file:///a/%C3%9C%20b.png> <file:///a/%23%3F%25.png> end "));
    check("one at a time", open("paint", {"/a/1", "/a/2"}, 2).count(QStringLiteral("--file=/a/")) == 2 ? QStringLiteral("2") : QStringLiteral("?"), QStringLiteral("2"));
    check("without a place for it", open("silent", {"/a/1"}, 1), QStringLiteral("</a/1> end "));
    check("without files", open("text", {}, 1), QStringLiteral("end "));
    check("a name that is no text", open("text", {odd, "/a/2"}, 1), QString::fromLatin1("<" + odd + "> </a/2> end "));

    // The setting for GTK 4 counts for the next program, also when somebody else has changed the file.
    const auto drawing = [&](const char *set) {
        write(QStringLiteral("config/labw10/labw10.conf"), QByteArray("[graphics]\ngtk4=") + set + '\n');
        return open("gtk", {}, 1);
    };
    qputenv("WLR_RENDERER", "pixman");
    check("no card for programs", drawing("auto"), QStringLiteral("cairo end "));
    check("switched on there", drawing("on"), QStringLiteral("nothing end "));
    check("switched off", drawing("off"), QStringLiteral("cairo end "));
    qputenv("GSK_RENDERER", "cairo"); // from the program that started this one
    check("on again", drawing("on"), QStringLiteral("nothing end "));
    qputenv("GSK_RENDERER", "vulkan"); // from the user
    check("another choice of the user", drawing("on"), QStringLiteral("vulkan end "));

    printf(failed ? "%d failed\n" : "all right\n", failed);
    return failed;
}
