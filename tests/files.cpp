// SPDX-License-Identifier: GPL-2.0-or-later
// Checks making, linking and renaming files in a temporary folder. Prints what is wrong and returns how many checks failed.
#include "../src/common/fileops.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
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
        QFile f;
        FILE *from = fopen((d + '/' + name).constData(), "rb");
        return from && f.open(from, QIODevice::ReadOnly, QFile::AutoCloseHandle) ? f.readAll() : QByteArray("(cannot be read)");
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
    check("another target", say(setLink(d + "/Text - Shortcut (2).txt", d + "/Copy.odt")), "done");
    check("it leads there", QFile::symLinkTarget(dir.filePath(QStringLiteral("Text - Shortcut (2).txt"))).toUtf8().replace(d, "~"), "~/Copy.odt");
    check("a file is no link", say(setLink(d + "/Copy.odt", "/x")), "EINVAL");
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
    // the Recycle Bin
    qputenv("XDG_DATA_HOME", d + "/data");
    const auto files = [](const QByteArray &folder) {
        QByteArray all;
        for (const auto &e : std::filesystem::directory_iterator(folder.toStdString())) // Qt stops at a name that is no text.
            all += QByteArray::fromStdString(e.path().filename().string()) + ' ';
        return all;
    };
    const auto put = [&](const QByteArray &name) { const Made m = toBin(name); return m.error ? say(m) : QByteArray(m.name).replace(d, "~"); };
    check("into the bin", put(d + "/Text.txt"), "~/data/Trash/files/Text.txt");
    check("it is gone", QFile::exists(dir.filePath(QStringLiteral("Text.txt"))) ? "there" : "gone", "gone");
    const QByteArrayList note = text("data/Trash/info/Text.txt.trashinfo").split('\n');
    check("its note", note.value(0) + ' ' + note.value(1), "[Trash Info] Path=" + d + "/Text.txt");
    check("its date", QDateTime::fromString(QString::fromLatin1(note.value(2)), QStringLiteral("'DeletionDate='yyyy-MM-ddTHH:mm:ss")).secsTo(QDateTime::currentDateTime()) < 60 ? "now" : note.value(2), "now");
    check("again", (makeFile(d, QStringLiteral("Text.txt")), put(d + "/Text.txt")), "~/data/Trash/files/Text (2).txt");
    check("a link to nothing", put(d + "/lost"), "~/data/Trash/files/lost");
    check("a folder", put(d + "/New folder (2)"), "~/data/Trash/files/New folder (2)");
    check("a name that is no text", (setName(d + "/Copy.odt", odd), put(d + '/' + odd)), "~/data/Trash/files/" + odd);
    check("its note", text("data/Trash/info/" + odd + ".trashinfo").split('\n').value(1), "Path=" + d + "/odd%20%FF%E9.txt");
    const QByteArray large = QByteArray("\xc3\xbc").repeated(125);
    check("a long name", (makeFolder(d, QString::fromUtf8(large)), put(d + '/' + large)), "~/data/Trash/files/" + large.left(234));
    check("a file that is gone", put(d + "/gone"), "ENOENT");
    check("as many notes as files", QByteArray::number(files(d + "/data/Trash/info").count("trashinfo")), "6");
    // on another drive
    const QByteArray other = "/dev/shm/labw10-test-" + QByteArray::number(getpid()), bin = "/dev/shm/.Trash-" + QByteArray::number(getuid());
    struct stat a, b;
    if (!mkdir(other.constData(), 0700) && !stat(other.constData(), &a) && !stat(d.constData(), &b) && a.st_dev != b.st_dev) {
        const bool before = QFile::exists(QFile::decodeName(bin));
        const QByteArray name = other.mid(9) + " x";
        makeFile(other, QString::fromUtf8(name));
        check("another drive", put(other + '/' + name), bin + "/files/" + name);
        QFile n(QFile::decodeName(bin + "/info/" + name + ".trashinfo"));
        check("its note", n.open(QIODevice::ReadOnly) ? n.readAll().split('\n').value(1) : "?", "Path=" + other.mid(9) + '/' + QByteArray(name).replace(' ', "%20"));
        unlink((bin + "/files/" + name).constData());
        n.remove();
        if (!before)
            rmdir((bin + "/files").constData()), rmdir((bin + "/info").constData()), rmdir(bin.constData());
    }
    rmdir(other.constData());
    if (getuid()) {
        chmod((d + "/New folder").constData(), 0700);
        makeFile(d + "/New folder", QStringLiteral("kept"));
        chmod((d + "/New folder").constData(), 0500);
        check("not allowed", put(d + "/New folder/kept"), "EACCES");
        check("no note is left", QByteArray::number(files(d + "/data/Trash/info").count("kept")), "0");
        chmod((d + "/New folder").constData(), 0500);
        check("not allowed", say(makeFolder(d + "/New folder", QStringLiteral("a"))), "EACCES");
        chmod((d + "/New folder").constData(), 0700);
    }
    std::filesystem::remove_all(d.toStdString());
    printf(failed ? "%d checks failed\n" : "all right\n", failed);
    return failed;
}
