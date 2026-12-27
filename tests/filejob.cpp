// SPDX-License-Identifier: GPL-2.0-or-later
// Checks copying, moving and deleting with sample files in temporary folders: that everything arrives, that nothing is lost when it is
// cancelled or something goes wrong, and which questions come. Prints what is wrong and returns how many checks failed.
//   test-filejob [<folder> <folder on another drive>]   with the drives to be used. Without them it takes the ones for temporary files.
//   test-filejob full <folder> <small drive>
//   test-filejob pull <folder> <drive that somebody pulls out>, and afterwards: test-filejob check <folder> <drive>
#include "../src/common/fileops.h"
#include "../src/files/filejob.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/un.h>
#include <sys/xattr.h>
#include <unistd.h>

static int failed;
static void check(const char *what, const QByteArray &is, const QByteArray &should)
{
    if (is == should)
        return;
    ++failed;
    // only where it differs
    const QByteArrayList a = is.split('\n'), b = should.split('\n');
    qsizetype n = 0;
    while (n < a.size() && n < b.size() && a[n] == b[n])
        ++n;
    printf("%s:\n  %s\n  but should be\n  %s\n", what, a.value(n, "(nothing more)").left(300).constData(), b.value(n, "(nothing more)").left(300).constData());
}
static void check(const char *what, bool is) { check(what, is ? "yes" : "no", "yes"); }

// What a drive can keep
struct Can { bool links, modes, notes, strange; };
static Can test(const QByteArray &folder)
{
    const QByteArray f = folder + "/probe";
    struct stat s;
    Can c;
    close(open(f.constData(), O_CREAT | O_WRONLY, 0600));
    c.modes = !chmod(f.constData(), 0640) && !stat(f.constData(), &s) && (s.st_mode & 0777) == 0640;
    c.notes = !setxattr(f.constData(), "user.test", "x", 1, 0);
    c.links = !symlink("x", (f + ".link").constData());
    c.strange = close(open((f + "\xff:\n\"*").constData(), O_CREAT | O_WRONLY, 0600)) == 0;
    unlink((f + "\xff:\n\"*").constData());
    unlink((f + ".link").constData());
    unlink(f.constData());
    return c;
}

static QByteArray random(qsizetype size)
{
    QByteArray data(size, Qt::Uninitialized);
    for (char &c : data)
        c = char(QRandomGenerator::global()->generate());
    return data;
}
static void write(const QByteArray &file, const QByteArray &data, int mode = 0644, qint64 time = 1700000000)
{
    const int fd = open(file.constData(), O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0 || ::write(fd, data.constData(), data.size()) != data.size())
        printf("cannot write %s: %s\n", file.constData(), strerror(errno));
    fchmod(fd, mode);
    const timespec times[] = {{time, 0}, {time, 0}};
    futimens(fd, times);
    close(fd);
}
static QByteArray read(const QByteArray &file)
{
    QFile f(QFile::decodeName(file));
    FILE *from = fopen(file.constData(), "rbe");
    return from && f.open(from, QIODevice::ReadOnly, QFile::AutoCloseHandle) ? f.readAll() : QByteArray("(cannot be read)");
}
static QList<QByteArray> names(const QByteArray &folder)
{
    QList<QByteArray> all;
    if (DIR *d = opendir(folder.constData())) {
        while (const dirent *e = readdir(d))
            if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
                all << QByteArray(e->d_name);
        closedir(d);
    }
    std::sort(all.begin(), all.end());
    return all;
}
// Everything in a folder, one line each, as far as both drives can keep it
static Can can;
static void describe(const QByteArray &path, const QByteArray &name, QByteArray &text)
{
    struct stat s;
    if (lstat(path.constData(), &s)) {
        text += name.toPercentEncoding("/") + " (nothing)\n";
        return;
    }
    text += name.toPercentEncoding("/") + ' ';
    if (S_ISLNK(s.st_mode)) {
        QByteArray to(PATH_MAX, 0);
        to.truncate(qMax(ssize_t(0), readlink(path.constData(), to.data(), to.size())));
        text += "-> " + to + '\n';
        return;
    }
    if (can.modes)
        text += QByteArray::number(s.st_mode & 0777, 8) + ' ';
    char note[64];
    if (const ssize_t n = can.notes ? getxattr(path.constData(), "user.test", note, sizeof note) : 0; n > 0)
        text += '[' + QByteArray(note, n) + "] ";
    if (S_ISDIR(s.st_mode)) {
        text += "folder\n";
        for (const QByteArray &n : names(path))
            describe(path + '/' + n, name + '/' + n, text);
        return;
    }
    text += QByteArray::number(qint64(s.st_mtim.tv_sec) & ~1) + ' ' + QByteArray::number(qint64(s.st_size)) + ' ';
    text += S_ISREG(s.st_mode) && s.st_size < 100000000 ? QCryptographicHash::hash(read(path), QCryptographicHash::Md5).toHex().left(8) : QByteArray("special");
    text += '\n';
}
static QByteArray tree(const QByteArray &path)
{
    QByteArray text;
    describe(path, ".", text);
    return text;
}

static void clear(const QByteArray &path)
{
    struct stat s;
    if (lstat(path.constData(), &s))
        return;
    if (S_ISDIR(s.st_mode)) {
        chmod(path.constData(), 0700);
        for (const QByteArray &n : names(path))
            clear(path + '/' + n);
        rmdir(path.constData());
    } else {
        unlink(path.constData());
    }
}

// Files of all kinds and names
static void sample(const QByteArray &at)
{
    mkdir(at.constData(), 0755);
    for (const char *d : {"/one", "/one/two", "/one/two/three", "/empty", "/closed"})
        mkdir((at + d).constData(), 0755);
    write(at + "/nothing", "");
    write(at + "/one/small.txt", "hello\n", 0640, 1600000000);
    write(at + "/one/two/program", random(5000), 0755);
    write(at + "/one/two/three/large.bin", random(3 << 20), 0600, 1500000000);
    write(at + "/one/.hidden", "x");
    write(at + "/closed/in there", "y", 0400);
    write(at + "/-rf", "z");
    write(at + "/two  spaces.tar.gz", random(70000));
    write(at + '/' + QByteArray(NAME_MAX - 4, 'n') + ".txt", "long");
    write(at + "/Ünïcödé 文件.txt", "u");
    if (can.strange) {
        write(at + "/no \xff\xfe text", "bytes");
        write(at + "/line\nbreak: \"*?", "lines");
    }
    if (can.links) {
        symlink("small.txt", (at + "/one/link").constData());
        symlink("/nowhere/at all", (at + "/one/broken").constData());
        symlink("..", (at + "/one/two/up").constData());
    }
    if (can.notes) {
        setxattr((at + "/one/small.txt").constData(), "user.test", "note", 4, 0);
        setxattr((at + "/empty").constData(), "user.test", "folder", 6, 0);
    }
    const int fd = open((at + "/holes").constData(), O_CREAT | O_WRONLY | O_CLOEXEC, 0644);
    if (pwrite(fd, "a", 1, 1 << 20) + pwrite(fd, "b", 1, 9 << 20) != 2 || ftruncate(fd, 12 << 20))
        printf("no file with holes\n");
    close(fd);
    write(at + "/old", "o", 0644, 1000000000);
}

// Runs a job and writes down its questions.
struct Run {
    QByteArray asked;
    QList<FileJob::Task> made;
    bool all = false, cancelled = false;
    FileJob::State state;
    qint64 ms = 0;
};
using Answers = std::function<FileJob::Answer(const FileJob::Trouble &)>;
using Choices = std::function<FileJob::Conflict::Choice(const FileJob::Conflict &)>;
static QByteArray errorName(int e)
{
    static const QHash<int, QByteArray> own{{FileJob::IntoItself, "into itself"}, {FileJob::SamePlace, "same place"}, {FileJob::FileThere, "file there"}, {FileJob::FolderThere, "folder there"}, {FileJob::WrongKind, "wrong kind"}, {FileJob::Unwritten, "unwritten"}};
    return own.contains(e) ? own.value(e) : QByteArray(strerrorname_np(e));
}
static Run run(FileJob::Kind kind, const QList<FileJob::Task> &tasks, const Answers &answers = {}, const Choices &choices = {}, const std::function<void(FileJob &)> &beside = {})
{
    Run r;
    FileJob job(kind, tasks);
    job.trouble = [&](const FileJob::Trouble &t) {
        r.asked += errorName(t.error) + ' ' + t.file.mid(t.file.lastIndexOf('/') + 1).left(40) + (t.missing ? " missing" : "") + '|';
        return answers ? answers(t) : FileJob::Cancel;
    };
    job.conflicts = [&](QList<FileJob::Conflict> &all) {
        r.asked += QByteArray::number(all.size()) + " conflicts|";
        for (FileJob::Conflict &c : all)
            c.choice = choices ? choices(c) : FileJob::Conflict::Skip;
        return bool(choices);
    };
    QElapsedTimer t;
    t.start();
    const std::unique_ptr<QThread> thread(QThread::create([&] { r.all = job.run(); }));
    thread->setStackSize(FileJob::stack);
    thread->start();
    if (beside)
        beside(job);
    thread->wait();
    r.ms = t.elapsed();
    r.made = job.made();
    r.cancelled = job.isCancelled();
    r.state = job.state();
    return r;
}
static QByteArray told(const Run &r)
{
    const FileJob::State &s = r.state;
    return r.asked + (r.all ? "all" : "partly") + (r.cancelled ? ", cancelled" : "") + (s.items == s.allItems && s.bytes == s.allBytes ? "" : ", counted " + QByteArray::number(s.items) + '/' + QByteArray::number(s.allItems) + ' ' + QByteArray::number(s.bytes) + '/' + QByteArray::number(s.allBytes));
}
static QByteArray after(const Run &r, const std::function<QByteArray()> &then) { return told(r) + ' ' + then(); } // in this order
static bool isThere(const QByteArray &path) { struct stat s; return !lstat(path.constData(), &s); }
static bool hasHidden(const QByteArray &path)
{
    for (const QByteArray &n : names(path)) {
        struct stat s;
        if (n.startsWith(".labw10-") || (!lstat((path + '/' + n).constData(), &s) && S_ISDIR(s.st_mode) && hasHidden(path + '/' + n)))
            return true;
    }
    return false;
}
static const auto leave = [](const FileJob::Trouble &) { return FileJob::Leave; };
static Choices always(FileJob::Conflict::Choice c) { return [c](const FileJob::Conflict &) { return c; }; }

// On a drive that is too small for all of it
static int full(const QByteArray &a, const QByteArray &b)
{
    using Kind = FileJob::Kind;
    const auto fill = [&] {
        for (const QByteArray &d : {a + "/s", b + "/s", b + "/filler"})
            clear(d);
        mkdir((a + "/s").constData(), 0755);
        for (int i = 0; i < 12; ++i)
            write(a + "/s/f" + QByteArray::number(i), random(1000000));
    };
    const auto intact = [&](Kind kind) {
        int wrong = 0;
        for (int i = 0; i < 12; ++i) {
            const QByteArray f = "/s/f" + QByteArray::number(i);
            wrong += (kind == Kind::Copy && !isThere(a + f)) || (!isThere(a + f) && !isThere(b + f)) || (isThere(a + f) && isThere(b + f) && read(a + f) != read(b + f)) || (isThere(b + f) && read(b + f).size() != 1000000);
        }
        return wrong == 0 && !hasHidden(b);
    };
    struct statfs drive;
    statfs(b.constData(), &drive);
    printf("%s: %lld KB free\n", b.constData(), qint64(drive.f_bavail) * drive.f_bsize / 1024);
    for (const Kind kind : {Kind::Copy, Kind::Move}) {
        fill();
        Run r = run(kind, {{a + "/s", b + "/s"}});
        check("asks before it begins", told(r).startsWith("ENOSPC s missing|partly, cancelled") && !isThere(b + "/s") && names(a + "/s").size() == 12);
        r = run(kind, {{a + "/s", b + "/s"}}, leave);
        printf("  %s\n", told(r).constData());
        check("some of it", r.asked.startsWith("ENOSPC s missing|ENOSPC f") && !names(b + "/s").isEmpty() && names(b + "/s").size() < 12 && intact(kind));
        fill();
        r = run(kind, {{a + "/s", b + "/s"}}, [](const FileJob::Trouble &t) { return t.file.endsWith("/s") ? FileJob::Leave : FileJob::Cancel; });
        check("cancelled when it is full", r.cancelled && intact(kind));
        fill();
        write(b + "/filler", QByteArray(9000000, 'x'));
        for (int i = 6; i < 12; ++i)
            unlink((a + "/s/f" + QByteArray::number(i)).constData());
        r = run(kind, {{a + "/s", b + "/s"}}, [&](const FileJob::Trouble &t) {
            if (t.file.endsWith("/s"))
                return FileJob::Leave;
            unlink((b + "/filler").constData());
            return FileJob::Again;
        });
        check("again, with more space", r.all && names(b + "/s").size() == 6);
    }
    for (const QByteArray &n : names(b))
        clear(b + '/' + n);
    printf(failed ? "%d failed\n" : "all right\n", failed);
    return failed;
}

// Moves files to a drive that is pulled out in the middle: somebody else does that as soon as the file "now" is there. Then "check" looks
// for them on both sides, when the drive is back.
static int pull(const QByteArray &a, const QByteArray &b, bool checks)
{
    const int count = 4000; // The originals go in portions of 1000.
    const auto data = [](int i) {
        QByteArray d(i % 100 ? 3000 : 1500000, Qt::Uninitialized);
        for (qsizetype n = 0; n < d.size(); ++n)
            d[n] = char((n * 31 + i * 7 + (n >> 9)) & 0xff);
        return d;
    };
    if (checks) {
        int here = 0, there = 0, lost = 0, broken = 0;
        for (int i = 0; i < count; ++i) {
            const QByteArray f = "/m/f" + QByteArray::number(i);
            const bool x = isThere(a + f), y = isThere(b + f);
            here += x;
            there += y;
            lost += !(x && read(a + f) == data(i)) && !(y && read(b + f) == data(i));
            broken += y && read(b + f) != data(i);
        }
        printf("  %d files here, %d there, %d lost, %d broken there\n", here, there, lost, broken);
        return lost;
    }
    mkdir((a + "/m").constData(), 0755);
    for (int i = 0; i < count; ++i)
        write(a + "/m/f" + QByteArray::number(i), data(i));
    int questions = 0;
    const Run r = run(FileJob::Move, {{a + "/m", b + "/m"}}, [&](const FileJob::Trouble &) { return ++questions < 5 ? FileJob::Leave : FileJob::Cancel; }, {}, [&](FileJob &job) {
        while (job.state().counting || job.state().items < count * 5 / 8)
            QThread::usleep(200);
        write(a + "/now", "x");
    });
    printf("  %s (%lld ms)\n", told(r).left(300).constData(), r.ms);
    return 0;
}

int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    umask(022);
    if (argc == 4 && !qstrcmp(argv[1], "full"))
        return full(argv[2], argv[3]);
    if (argc == 4 && (!qstrcmp(argv[1], "pull") || !qstrcmp(argv[1], "check")))
        return pull(argv[2], argv[3], argv[1][0] == 'c');
    const QTemporaryDir near(argc > 2 ? QString::fromLocal8Bit(argv[1]) + QStringLiteral("/test-XXXXXX") : QString()), far(argc > 2 ? QString::fromLocal8Bit(argv[2]) + QStringLiteral("/test-XXXXXX") : QStringLiteral("/dev/shm/test-XXXXXX"));
    const QByteArray a = QFile::encodeName(near.path()), b = QFile::encodeName(far.path());
    const Can one = test(a), two = test(b);
    can = {one.links && two.links, one.modes && two.modes, one.notes && two.notes, one.strange && two.strange};
    struct stat s, t;
    stat(a.constData(), &s);
    stat(b.constData(), &t);
    const bool isFar = s.st_dev != t.st_dev;
    if (argc > 2)
        printf("%s and %s: links %d, modes %d, notes %d, strange names %d, other drive %d\n", a.constData(), b.constData(), can.links, can.modes, can.notes, can.strange, isFar);
    using Kind = FileJob::Kind;
    using Task = FileJob::Task;

    // everything arrives, and the original stays as it was
    sample(a + "/src");
    const QByteArray whole = tree(a + "/src");
    for (const QByteArray &to : {a, b}) {
        const Run r = run(Kind::Copy, {{a + "/src", to + "/copy"}});
        check("copy", told(r), "all");
        check("the copy", tree(to + "/copy"), whole);
        check("the original", tree(a + "/src"), whole);
        check("made", r.made.size() == 1 && r.made.first().to == to + "/copy");
        const int fd = open((a + "/src/holes").constData(), O_RDONLY | O_CLOEXEC);
        if (!stat((to + "/copy/holes").constData(), &s) && lseek(fd, 0, SEEK_DATA) > 0) // Not every drive tells where they are.
            check("holes", s.st_blocks < 1000 || to == b);
        close(fd);
        clear(to + "/copy");
    }

    // to another drive and back
    Run r = run(Kind::Move, {{a + "/src", b + "/moved"}});
    check("move", told(r), "all");
    check("arrived", tree(b + "/moved"), whole);
    check("the original is gone", names(a).isEmpty());
    r = run(Kind::Move, {{b + "/moved", b + "/there"}});
    check("move on the same drive", told(r) + ' ' + QByteArray::number(r.state.allItems), "all 1");
    r = run(Kind::Move, {{b + "/there", a + "/src"}});
    check("back", told(r), "all");
    check("arrived again", tree(a + "/src"), whole);

    // names in the same folder
    const auto into = [](const QByteArray &folder, const QList<QByteArray> &files, Kind kind) {
        QByteArrayList all;
        for (const Task &t : FileJob::into(folder, files, kind))
            all << t.to.mid(folder.size() + 1);
        return all.join('|');
    };
    mkdir((a + "/n").constData(), 0755);
    write(a + "/n/Notes.txt", "1");
    write(a + "/n/v1.2", "1");
    mkdir((a + "/n/a.b").constData(), 0755);
    const QList<QByteArray> three{a + "/n/Notes.txt", a + "/n/a.b", a + "/n/v1.2"};
    check("copies beside the originals", into(a + "/n", three, Kind::Copy), "Notes - Copy.txt|a.b - Copy|v1 - Copy.2");
    write(a + "/n/Notes - Copy.txt", "2");
    check("the next ones", into(a + "/n", {three[0], three[0]}, Kind::Copy), "Notes - Copy (2).txt|Notes - Copy (3).txt");
    check("moving to the same place", into(a + "/n", three, Kind::Move), "");
    check("another folder", into(a, three, Kind::Copy), "Notes.txt|a.b|v1.2");
    check("a long name", QByteArray::number(FileOps::extended(QByteArray(NAME_MAX - 4, 'n') + ".txt", QStringLiteral(" - Copy"), false).size()) + ' ' + FileOps::numbered(QString(250, QChar(0xfc)).toUtf8().left(254) + "", 2, true).right(6), QByteArray::number(NAME_MAX) + " \xc3\xbc (2)");

    // questions
    check("into itself", told(run(Kind::Copy, FileJob::into(a + "/src/one/two", {a + "/src"}, Kind::Copy), leave)).left(16), "into itself src|");
    check("into a folder in it, by another way", can.links ? (symlink((a + "/src/one").constData(), (a + "/way").constData()), told(run(Kind::Move, FileJob::into(a + "/way", {a + "/src"}, Kind::Move), leave)).left(16)) : "into itself src|", "into itself src|");
    check("still there", tree(a + "/src"), whole);
    check("onto itself", told(run(Kind::Copy, {{a + "/n/Notes.txt", a + "/n/Notes.txt"}}, leave)), "same place Notes.txt|partly");
    check("a folder onto itself", told(run(Kind::Move, {{a + "/n", a + "/n"}}, leave)), "same place n|partly");
    write(a + "/file", "f");
    check("a folder in place of a file", told(run(Kind::Copy, {{a + "/n", a + "/file"}}, leave)), "file there n|partly");
    check("a file in place of a folder", told(run(Kind::Copy, {{a + "/file", a + "/n/a.b"}}, leave)), "folder there file|partly");
    check("nothing there", told(run(Kind::Copy, {{a + "/nowhere", a + "/x"}}, leave)), "ENOENT nowhere|partly");
    check("no folder to go to", told(run(Kind::Copy, {{a + "/file", a + "/nowhere/x"}}, leave)), "ENOENT file|partly");

    // folders are joined
    const auto join = [&](Kind kind, const Choices &c, const QByteArray &to) {
        for (const QByteArray &d : {a + "/x", to + "/y"}) {
            clear(d);
            mkdir(d.constData(), 0755);
            mkdir((d + "/sub").constData(), 0755);
        }
        write(a + "/x/only here", "1");
        write(a + "/x/both.txt", "new");
        write(a + "/x/sub/both.txt", "newer");
        write(a + "/x/sub/only here", "2");
        write(to + "/y/both.txt", "old");
        write(to + "/y/sub/both.txt", "older");
        write(to + "/y/only there", "3");
        const Run r = run(kind, {{a + "/x", to + "/y"}}, {}, c);
        QByteArrayList got;
        for (const char *n : {"/both.txt", "/both (2).txt", "/sub/both.txt", "/only here", "/sub/only here", "/only there"})
            got << (isThere(to + "/y" + n) ? read(to + "/y" + n) : "-");
        check("no hidden files", !hasHidden(to + "/y"));
        return told(r) + ": " + got.join(' ') + ", left: " + names(a + "/x").join(' ') + ' ' + QByteArray::number(r.made.size());
    };
    for (const QByteArray &to : {a, b}) {
        check("replace", join(Kind::Copy, always(FileJob::Conflict::Replace), to), "2 conflicts|all: new - newer 1 2 3, left: both.txt only here sub 4");
        check("skip", join(Kind::Copy, always(FileJob::Conflict::Skip), to), "2 conflicts|partly: old - older 1 2 3, left: both.txt only here sub 2");
        check("both", join(Kind::Copy, always(FileJob::Conflict::Both), to), "2 conflicts|all: old new older 1 2 3, left: both.txt only here sub 4");
        check("cancel", join(Kind::Copy, {}, to), "2 conflicts|partly, cancelled, counted 0/6 0/10: old - older - - 3, left: both.txt only here sub 0");
        check("move and replace", join(Kind::Move, always(FileJob::Conflict::Replace), to), "2 conflicts|all: new - newer 1 2 3, left:  4");
        check("move and skip", join(Kind::Move, always(FileJob::Conflict::Skip), to), "2 conflicts|partly: old - older 1 2 3, left: both.txt sub 2");
        check("move both", join(Kind::Move, always(FileJob::Conflict::Both), to), "2 conflicts|all: old new older 1 2 3, left:  4");
        check("one by one", join(Kind::Move, [](const FileJob::Conflict &c) { return c.to.contains("/sub/") ? FileJob::Conflict::Skip : FileJob::Conflict::Replace; }, to), "2 conflicts|partly: new - older 1 2 3, left: sub 3");
    }

    // two names of one file
    write(a + "/h1", "h");
    if (!link((a + "/h1").constData(), (a + "/h2").constData())) {
        check("move over another name of the same file", after(run(Kind::Move, {{a + "/h1", a + "/h2"}}), [&] { return read(a + "/h2") + (isThere(a + "/h1") ? " twice" : ""); }), "all h");
        mkdir((a + "/hard").constData(), 0755);
        write(a + "/hard/1", "same");
        for (const char *n : {"/hard/2", "/hard/3"})
            check("another name", !link((a + "/hard/1").constData(), (a + n).constData()));
        check("move a folder with such files", after(run(Kind::Move, {{a + "/hard", b + "/hard"}}), [&] { return names(b + "/hard").join(' ') + (isThere(a + "/hard") ? " not gone" : ""); }), "all 1 2 3");
    }

    // what cannot be copied
    mkdir((a + "/odd").constData(), 0755);
    write(a + "/odd/good", "g");
    if (!mkfifo((a + "/odd/pipe").constData(), 0644)) {
        const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_un at{AF_UNIX, {}};
        qstrncpy(at.sun_path, (a + "/odd/socket").constData(), sizeof at.sun_path);
        const bool bound = !bind(fd, reinterpret_cast<sockaddr *>(&at), sizeof at);
        check("pipe and socket", after(run(Kind::Copy, {{a + "/odd", b + "/odd"}}, leave), [&] { return names(b + "/odd").join(' '); }), bound ? "wrong kind pipe|wrong kind socket|partly good" : "wrong kind pipe|partly good");
        check("they stay when the others move", !isFar ? "all" : after(run(Kind::Move, {{a + "/odd", b + "/odd2"}}, leave), [&] { return names(a + "/odd").join(' '); }), !isFar ? "all" : bound ? "wrong kind pipe|wrong kind socket|partly pipe socket" : "wrong kind pipe|partly pipe");
        check("they can be deleted", told(run(Kind::Delete, {{a + "/odd", {}}})), "all");
        close(fd);
    }

    // folders that pass on their group, and one that can be filled but not read
    if (can.modes && geteuid()) {
        for (const QByteArray &to : {a, b}) {
            mkdir((to + "/group").constData(), 0755);
            chmod((to + "/group").constData(), 02755);
            mkdir((a + "/g").constData(), 0755);
            mkdir((a + "/g/in").constData(), 0755);
            check("copy into it", told(run(Kind::Copy, {{a + "/g", to + "/group/g"}})), "all");
            check("group of new folders", !stat((to + "/group/g/in").constData(), &s) && s.st_mode & S_ISGID);
            mkdir((to + "/drop").constData(), 0755);
            chmod((to + "/drop").constData(), 0300);
            write(a + "/dropped", "d");
            check("a folder that cannot be read", told(run(Kind::Move, {{a + "/dropped", to + "/drop/x"}})), "all");
            chmod((to + "/drop").constData(), 0755);
            check("it is in there", read(to + "/drop/x"), "d");
        }
    }

    // two names that are the same for some drives
    write(b + "/case", "1");
    if (isThere(b + "/CASE") && !isThere(a + "/FILE")) {
        mkdir((a + "/cases").constData(), 0755);
        write(a + "/cases/A.txt", "A");
        write(a + "/cases/a.txt", "a");
        check("capital letters", after(run(Kind::Move, {{a + "/cases", b + "/cases"}}, {}, always(FileJob::Conflict::Both)), [&] { return names(b + "/cases").join(' ') + ' ' + read(b + "/cases/A.txt") + read(b + "/cases/a (2).txt"); }), "1 conflicts|all A.txt a (2).txt Aa");
        check("another case for the same file", told(run(Kind::Move, {{b + "/cases/A.txt", b + "/cases/A.TXT"}})) + ' ' + names(b + "/cases").join(' '), "same place A.txt|partly, cancelled, counted 0/1 0/0 A.txt a (2).txt");
    }

    // no permission
    if (one.modes && geteuid()) {
        const auto locked = [&](Kind kind, const Answers &answers, int file, int folder) {
            clear(a + "/l");
            clear(b + "/l");
            mkdir((a + "/l").constData(), 0755);
            mkdir((a + "/l/in").constData(), 0755);
            write(a + "/l/1", "1");
            write(a + "/l/2", "2", file);
            write(a + "/l/in/3", "3");
            write(a + "/l/4", "4");
            chmod((a + "/l/in").constData(), folder);
            const Run r = run(kind, {{a + "/l", b + "/l"}}, answers);
            chmod((a + "/l/in").constData(), 0755);
            return told(r) + ' ' + names(b + "/l").join(' ') + ", left: " + names(a + "/l").join(' ');
        };
        check("a file that cannot be read", locked(Kind::Copy, leave, 0, 0755), "EACCES 2|partly 1 4 in, left: 1 2 4 in");
        if (isFar)
            check("moving it", locked(Kind::Move, leave, 0, 0755), "EACCES 2|partly 1 4 in, left: 2");
        check("a folder that cannot be read", locked(Kind::Copy, leave, 0644, 0), "EACCES in|partly 1 2 4, left: 1 2 4 in");
        if (isFar)
            check("a folder that nothing can leave", locked(Kind::Move, leave, 0644, 0555), "EACCES in|partly 1 2 4, left: in");
        if (isFar)
            check("try again", locked(Kind::Move, [&](const FileJob::Trouble &t) { chmod(t.file.constData(), 0755); return FileJob::Again; }, 0, 0), "EACCES 2|EACCES in|all 1 2 4 in, left: ");
        check("cancel", locked(Kind::Copy, {}, 0, 0755).left(26), "EACCES 2|partly, cancelled");
        mkdir((b + "/ro").constData(), 0555);
        check("write-protected folder", told(run(Kind::Copy, {{a + "/file", b + "/ro/file"}}, leave)), two.modes ? "EACCES file|partly" : "all");
        chmod((b + "/ro").constData(), 0755);
    }

    // deleting: also what is write-protected, but never what a link leads to
    sample(b + "/keep");
    sample(b + "/del");
    const QByteArray kept = tree(b + "/keep");
    if (two.links)
        symlink((b + "/keep").constData(), (b + "/del/one/way out").constData());
    chmod((b + "/del/closed").constData(), 0500);
    chmod((b + "/del/one/two").constData(), 0);
    check("delete", after(run(Kind::Delete, {{b + "/del", {}}}), [&] { return QByteArray(isThere(b + "/del") ? "not gone" : "gone"); }), "all gone");
    check("what the link led to", tree(b + "/keep"), kept);
    if (two.links) {
        symlink((b + "/keep").constData(), (b + "/l2").constData());
        check("delete a link", told(run(Kind::Delete, {{b + "/l2", {}}})), "all");
        check("its folder", tree(b + "/keep"), kept);
    }

    // very deep, with a path that is longer than any program may use at once
    {
        const int depth = 1500;
        const auto dig = [&](const QByteArray &from) {
            int at = open(from.constData(), O_PATH | O_DIRECTORY | O_CLOEXEC), deep = 0;
            mkdirat(at, "deep", 0755);
            for (int next; (next = openat(at, deep ? "folder" : "deep", O_PATH | O_DIRECTORY | O_CLOEXEC)) >= 0; ++deep) {
                close(at);
                at = next;
                if (deep < depth)
                    mkdirat(at, "folder", 0755);
            }
            close(at);
            return deep;
        };
        check("deep", QByteArray::number(dig(a)), QByteArray::number(depth + 1));
        r = run(Kind::Copy, {{a + "/deep", b + "/deep"}});
        check("copy it", told(r) + ' ' + QByteArray::number(r.state.items), "all " + QByteArray::number(depth + 1));
        check("move it", told(run(Kind::Move, {{a + "/deep", b + "/deep2"}})), "all");
        for (const char *n : {"/deep", "/deep2"})
            check("delete it", told(run(Kind::Delete, {{b + n, {}}})), "all");
    }

    // cancelled at any moment: every file is complete, and it is still there
    {
        QHash<QByteArray, QByteArray> files;
        const auto fill = [&] {
            clear(a + "/c");
            clear(b + "/c");
            mkdir((a + "/c").constData(), 0755);
            for (int d = 0; d < 10; ++d) {
                const QByteArray dir = "/c/d" + QByteArray::number(d);
                mkdir((a + dir).constData(), 0755);
                for (int f = 0; f < 12; ++f) {
                    const QByteArray name = dir + "/f" + QByteArray::number(f);
                    if (!files.contains(name))
                        files.insert(name, random(QRandomGenerator::global()->bounded(f % 4 ? 3000 : 400000)));
                    write(a + name, files.value(name));
                }
            }
        };
        fill();
        const int rounds = qEnvironmentVariableIntValue("ROUNDS") ? qEnvironmentVariableIntValue("ROUNDS") : 60;
        int wrong = 0, both = 0, hidden = 0, stopped = 0;
        for (int i = 0; i < rounds; ++i) {
            const Kind kind = i % 2 ? Kind::Move : Kind::Copy;
            const qint64 when = QRandomGenerator::global()->bounded(1, 122);
            const Run r = run(kind, {{a + "/c", b + "/c"}}, {}, {}, [when](FileJob &job) {
                for (FileJob::State s = job.state(); s.counting || (s.items < when && s.items < s.allItems - 1); s = job.state())
                    if (!s.counting && s.allItems == s.items)
                        return;
                job.cancel();
            });
            stopped += r.cancelled;
            for (auto f = files.cbegin(); f != files.cend(); ++f) {
                const bool here = isThere(a + f.key()), there = isThere(b + f.key());
                wrong += (here && read(a + f.key()) != *f) || (there && read(b + f.key()) != *f) || !(here || there) || (kind == Kind::Copy && !here);
                both += kind == Kind::Move && here && there;
            }
            hidden += hasHidden(b + "/c") || hasHidden(a + "/c");
            if (kind == Kind::Move)
                fill();
            else
                clear(b + "/c");
        }
        check("cancelled", stopped > rounds / 2);
        check("lost or half files, files in both places, hidden files", QByteArray::number(wrong) + ' ' + QByteArray::number(both) + ' ' + QByteArray::number(hidden), "0 0 0");
        r = run(Kind::Copy, {{a + "/c", b + "/c"}}, {}, {}, [](FileJob &job) {
            job.pause(true);
            QThread::msleep(100);
            const FileJob::State s = job.state();
            QThread::msleep(100);
            check("paused", job.state().items == s.items && s.items < 131);
            job.pause(false);
        });
        check("and goes on", told(r), "all");
        r = run(Kind::Copy, {{a + "/c", b + "/c3"}}, {}, {}, [](FileJob &job) { job.pause(true); job.cancel(); });
        check("cancelled while it is paused", r.cancelled);
    }

    // an original that changes while its copy is made
    if (isFar) {
        write(a + "/late", random(20 << 20));
        r = run(Kind::Move, {{a + "/late", b + "/late"}}, {}, {}, [&](FileJob &job) {
            while (job.state().bytes < 1 << 20 && job.state().counting | (job.state().items < 1))
                QThread::usleep(50);
            const int fd = open((a + "/late").constData(), O_WRONLY | O_APPEND | O_CLOEXEC);
            if (fd >= 0 && ::write(fd, "more", 4) == 4)
                close(fd);
        });
        const QByteArray left = isThere(a + "/late") ? read(a + "/late") : QByteArray(), copy = read(b + "/late");
        check("nothing of it is lost", left.endsWith("more") || copy.endsWith("more") || (left.isEmpty() && copy.size() == 20 << 20));
    }

    // many
    {
        clear(a + "/many");
        mkdir((a + "/many").constData(), 0755);
        const int count = 5000;
        for (int i = 0; i < count; ++i)
            write(a + "/many/Page " + QByteArray::number(i).rightJustified(5, '0') + ".txt", QByteArray(700, char('a' + i % 26)));
        const Run copy = run(Kind::Copy, {{a + "/many", b + "/many"}}), move = run(Kind::Move, {{a + "/many", b + "/many2"}}), gone = run(Kind::Delete, {{b + "/many", {}}, {b + "/many2", {}}});
        check("many files", told(copy) + ' ' + told(move) + ' ' + told(gone), "all all all");
        if (argc > 2)
            printf("%d files: copied in %lld ms, moved in %lld ms, deleted twice in %lld ms\n", count, copy.ms, move.ms, gone.ms);
    }

    for (const QByteArray &d : {a, b})
        for (const QByteArray &n : names(d))
            clear(d + '/' + n);
    printf(failed ? "%d failed\n" : "all right\n", failed);
    return failed;
}
