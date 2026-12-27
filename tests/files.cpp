// SPDX-License-Identifier: GPL-2.0-or-later
// Checks making, linking and renaming files in a temporary folder. Prints what is wrong and returns how many checks failed.
#include "../src/common/fileops.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

static int failed;
static void check(const char *what, const QByteArray &is, const QByteArray &should)
{
    if (is == should)
        return;
    ++failed;
    printf("%s: \"%s\", but should be \"%s\"\n", what, is.constData(), should.constData());
}
static QByteArray say(const FileOps::Made &m) { return m.error ? QByteArray(strerrorname_np(m.error)) : m.name; }
static QByteArray say(int error) { return error ? QByteArray(strerrorname_np(error)) : QByteArray("done"); }

int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    using namespace FileOps;
    for (const auto &[name, part] : {std::pair("Notes.txt", "Notes"), std::pair("a.b.c.txt", "a.b.c"), std::pair("photos.tar.gz", "photos"), std::pair(".bashrc", ".bashrc"), std::pair("no extension", "no extension"),
                                     std::pair("Report v1.2 for Anna", "Report v1.2 for Anna"), std::pair("x.myown", "x"), std::pair("ends with.", "ends with."), std::pair(".txt", ".txt"), std::pair("日本語.png", "日本語")})
        check("without extension", QString::fromUtf8(name).left(stem(QString::fromUtf8(name), false)).toUtf8(), part);
    check("a folder has none", numbered(QStringLiteral("v1.2"), 3, true).toUtf8(), "v1.2 (3)");

    const QTemporaryDir dir;
    const QByteArray d = dir.path().toUtf8(), odd = "odd \xff\xe9.txt";
    const auto text = [&](const QByteArray &name) {
        QFile f(QFile::decodeName(d + '/' + name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(cannot be read)");
    };
    check("folder", say(makeFolder(d, QStringLiteral("New folder"))), "New folder");
    check("another one", say(makeFolder(d, QStringLiteral("New folder"))), "New folder (2)");
    check("file", say(makeFile(d, QStringLiteral("Text.txt"))), "Text.txt");
    check("another one", say(makeFile(d, QStringLiteral("Text.txt"))), "Text (2).txt");
    check("a file in the way of a folder", say(makeFolder(d, QStringLiteral("Text.txt"))), "Text.txt (2)");
    QFile sample(dir.filePath(QStringLiteral("sample")));
    const QByteArray content = QByteArray("0123456789").repeated(20000);
    check("sample", sample.open(QIODevice::WriteOnly) && sample.write(content) == content.size() ? "written" : "?", "written");
    sample.close();
    check("a copy", say(makeFile(d, QStringLiteral("Copy.odt"), d + "/sample")), "Copy.odt");
    check("its content", text("Copy.odt") == content ? "same" : "different", "same");
    check("a sample that is gone", say(makeFile(d, QStringLiteral("x"), d + "/nothing")), "ENOENT");
    check("and nothing is left", QFile::exists(dir.filePath(QStringLiteral("x"))) ? "a file" : "nothing", "nothing");
    check("a sample that is a folder", say(makeFile(d, QStringLiteral("y"), d + "/New folder")), "EISDIR");
    check("and nothing is left", QFile::exists(dir.filePath(QStringLiteral("y"))) ? "a file" : "nothing", "nothing");
    check("link", say(makeLink(d, QStringLiteral("Text - Shortcut.txt"), d + "/Text.txt")), "Text - Shortcut.txt");
    check("another one", say(makeLink(d, QStringLiteral("Text - Shortcut.txt"), d + "/Text.txt")), "Text - Shortcut (2).txt");
    check("a folder that is gone", say(makeFolder(d + "/nowhere", QStringLiteral("a"))), "ENOENT");

    check("rename", say(setName(d + "/Text.txt", odd)), "done");
    check("a name that is no text", say(setName(d + '/' + odd, "Text.txt")), "done");
    check("a taken name", say(setName(d + "/Text.txt", "Copy.odt")), "EEXIST");
    check("which is still there", text("Copy.odt") == content ? "same" : "different", "same");
    check("a taken name of a link to nothing", (symlink("/nowhere", (d + "/lost").constData()), say(setName(d + "/Text.txt", "lost"))), "EEXIST");
    check("the same name", say(setName(d + "/Text.txt", "Text.txt")), "done");
    check("a file that is gone", say(setName(d + "/gone", "x")), "ENOENT");
    check("too long", say(setName(d + "/Text.txt", QByteArray(300, 'x'))), "ENAMETOOLONG");
    check("a link itself, not its target", (setName(d + "/Text - Shortcut.txt", "L"), QFileInfo(dir.filePath(QStringLiteral("L"))).isSymLink() && QFile::exists(dir.filePath(QStringLiteral("Text.txt"))) ? "both" : "?"), "both");
    if (getuid()) {
        chmod((d + "/New folder").constData(), 0500);
        check("not allowed", say(makeFolder(d + "/New folder", QStringLiteral("a"))), "EACCES");
        chmod((d + "/New folder").constData(), 0700);
    }
    printf(failed ? "%d checks failed\n" : "all right\n", failed);
    return failed;
}
