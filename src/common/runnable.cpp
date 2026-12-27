// SPDX-License-Identifier: GPL-2.0-or-later
#include "runnable.h"
#include "apps.h"
#include "desktopfile.h"
#include "fileops.h"
#include "filetype.h"
#include "mimeapps.h"
#include "thumbs.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// One line for each allowed file
static QString list() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/allowed"); }

static QByteArrayList allowedOnes()
{
    QFile f(list());
    return f.open(QIODevice::ReadOnly) ? f.readAll().split('\n') : QByteArrayList();
}

// Whether it was installed with the system. Drives from elsewhere can have files of root as well, so the place counts too.
static bool isOfSystem(const QByteArray &file)
{
    struct stat s;
    static const QByteArrayList places{"/usr/", "/opt/", "/etc/", "/bin/", "/sbin/", "/var/lib/", "/snap/", "/nix/store/", "/gnu/store/"};
    return std::any_of(places.cbegin(), places.cend(), [&file](const QByteArray &p) { return file.startsWith(p); }) && !stat(file.constData(), &s) && s.st_uid == 0 && access(file.constData(), W_OK);
}

// The id of an installed program that has this .desktop file, or one with the same content: people put copies on the desktop.
static QString installedId(const QByteArray &file, const QByteArray &content)
{
    const auto isCopy = [&content](const QString &other) {
        QFile f(other);
        return f.size() == content.size() && f.open(QIODevice::ReadOnly) && f.readAll() == content;
    };
    const QString path = QFile::decodeName(file), name = FileType::nameOf(file);
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        if (const QString real = QFileInfo(dir).canonicalFilePath(); !real.isEmpty() && path.startsWith(real + u'/'))
            return path.mid(real.size() + 1).chopped(8).replace(u'/', u'-');
        if (isCopy(dir + u'/' + name))
            return name.chopped(8);
    }
    // One that has been pinned can have another name there.
    const QDir own(QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation));
    for (const QString &other : own.entryList({QStringLiteral("*.desktop")}, QDir::Files))
        if (isCopy(own.filePath(other)))
            return other.chopped(8);
    return {};
}

// An ELF file that is no library. Some systems mark their libraries as executable as well.
static bool isProgram(const QByteArray &begin, const QByteArray &file)
{
    if (!begin.startsWith("\177ELF") || begin.size() < 18)
        return false;
    const int kind = begin[5] == 2 ? uchar(begin[17]) : uchar(begin[16]); // the order of the bytes depends on the processor
    return kind == 2 || (kind == 3 && !file.mid(file.lastIndexOf('/')).contains(".so"));
}

// The program that a script is written for, if it is not there. The first line names it, such as "#!/usr/bin/env python3".
static QString missing(const QByteArray &begin)
{
    const QByteArrayList words = begin.mid(2, qMax(qsizetype(0), begin.indexOf('\n') - 2)).simplified().split(' ');
    const bool looked = words.first().endsWith("/env") && words.size() > 1 && !words[1].startsWith('-') && !words[1].contains('=');
    const QString program = QFile::decodeName(looked ? words[1] : words.first());
    return QStandardPaths::findExecutable(program).isEmpty() ? program : QString();
}

Runnable Runnable::of(const QByteArray &given, const QString &type)
{
    Runnable r;
    r.type = type;
    char real[PATH_MAX];
    r.file = realpath(given.constData(), real) ? QByteArray(real) : given;
    struct stat s;
    if ((r.allowed = stat(r.file.constData(), &s) || !S_ISREG(s.st_mode)))
        return r;
    const bool mayRun = !access(r.file.constData(), X_OK);
    QByteArray begin(4096, Qt::Uninitialized);
    const int fd = open(r.file.constData(), O_RDONLY | O_CLOEXEC);
    begin.truncate(fd < 0 ? 0 : qMax(ssize_t(0), read(fd, begin.data(), begin.size())));
    if (fd >= 0)
        close(fd);

    // The name counts first: a file that looks like a picture never runs, whatever is in it. On some drives every file is executable.
    const QMimeType t = QMimeDatabase().mimeTypeForName(type);
    static const QStringList guests{QStringLiteral("application/vnd.microsoft.portable-executable"), QStringLiteral("application/x-ms-dos-executable"), QStringLiteral("application/x-msdownload"), QStringLiteral("application/x-msi"),
                                    QStringLiteral("application/x-ms-shortcut"), QStringLiteral("application/x-bat"), QStringLiteral("application/java-archive"), QStringLiteral("application/x-java-jnlp-file")};
    const bool unknown = !t.isValid() || t.isDefault() || (t.name() == u"text/plain" && !FileType::nameOf(r.file).contains(u'.')), code = t.inherits(QStringLiteral("application/x-executable")) || t.name() == u"application/x-pie-executable" || t.name() == u"application/x-sharedlib";
    if (t.inherits(QStringLiteral("application/x-desktop"))) {
        QFile f(QFile::decodeName(r.file));
        const QByteArray content = f.open(QIODevice::ReadOnly) ? f.read(1 << 20) : QByteArray();
        const DesktopFile::Group g = DesktopFile::read(f.fileName()).value(QStringLiteral("Desktop Entry"));
        const QString what = g.value(QStringLiteral("Type"));
        r.kind = what == u"Application" ? Starter : what == u"Link" ? Place : No;
        r.name = DesktopFile::text(g, QStringLiteral("Name"));
        r.command = g.value(r.kind == Place ? QStringLiteral("URL") : QStringLiteral("Exec"));
        r.icon = g.value(QStringLiteral("Icon"));
        r.folder = DesktopFile::text(g, QStringLiteral("Path"));
        r.terminal = DesktopFile::yes(g, QStringLiteral("Terminal"));
        r.mark = "sha256 " + QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex();
        static const QStringList harmless{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("ftp"), QStringLiteral("mailto"), QStringLiteral("file"), QStringLiteral("smb"), QStringLiteral("sftp"), QStringLiteral("computer"), QStringLiteral("trash")};
        if (r.kind == Starter && r.file.endsWith(".desktop"))
            r.installed = installedId(r.file, content);
        r.allowed = r.kind == Place ? harmless.contains(QUrl(r.command).scheme()) : !r.installed.isEmpty();
    } else {
        if (guests.contains(t.name()))
            r.kind = Guest;
        else if ((code || unknown) && (isProgram(begin, r.file) || (fd < 0 && mayRun)))
            r.kind = Program;
        else if (mayRun && (begin.startsWith("#!") ? code || unknown || t.name().contains(u"/x-") : t.name().endsWith(u"/x-shellscript")))
            r.kind = Script;
        r.plain = !begin.startsWith("#!");
        r.missing = r.kind == Script && !r.plain ? ::missing(begin) : QString();
        r.mark = Thumbs::address(r.file) + ' ' + QByteArray::number(qint64(s.st_ino)) + ' ' + QByteArray::number(qint64(s.st_size)) + ' ' + QByteArray::number(qint64(s.st_ctim.tv_sec)) + '.' + QByteArray::number(qint64(s.st_ctim.tv_nsec));
    }
    r.allowed = r.kind == No || r.allowed || isOfSystem(r.file) || allowedOnes().contains(r.mark);
    return r;
}

bool Runnable::isRunner(const App *app)
{
    static const QStringList words{QStringLiteral("wine"), QStringLiteral("java"), QStringLiteral("jdk"), QStringLiteral("jre"), QStringLiteral("bottles"), QStringLiteral("proton"), QStringLiteral("lutris"), QStringLiteral("crossover"), QStringLiteral("mono")};
    return app && std::any_of(words.cbegin(), words.cend(), [app](const QString &w) { return app->exec.contains(w, Qt::CaseInsensitive); });
}

void Runnable::allow()
{
    // Programs from the Internet are not executable at first.
    if (struct stat s; kind == Program && access(file.constData(), X_OK) && !stat(file.constData(), &s) && !chmod(file.constData(), (s.st_mode & 07777) | S_IXUSR))
        *this = of(file, type);
    allowed = true;
    if (kind == No || mark.isEmpty())
        return;
    QDir().mkpath(QFileInfo(list()).path());
    QLockFile lock(list() + QStringLiteral(".lock"));
    lock.tryLock(1000);
    QByteArrayList all = allowedOnes();
    const QByteArray same = mark.startsWith("file:") ? mark.left(mark.indexOf(' ') + 1) : mark; // An address has no spaces.
    all.removeIf([&same](const QByteArray &l) { return l.isEmpty() || l.startsWith(same); });
    all << mark;
    QSaveFile f(list());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(all.mid(qMax(qsizetype(0), all.size() - 2000)).join('\n') + '\n');
        f.commit();
    }
}

bool Runnable::takesFiles() const
{
    static const QRegularExpression place(QStringLiteral("(^|[^%])(%%)*%[fFuU]"));
    return missing.isEmpty() && (kind == Program || kind == Script || (kind == Starter && command.contains(place)));
}

bool Runnable::start(const QByteArrayList &files) const
{
    if (kind == Guest)
        return Apps::open(MimeApps::usual(type), {file});
    if (kind == Place)
        return !command.isEmpty() && Apps::start({QStringLiteral("xdg-open"), command});
    App a;
    a.id = FileType::nameOf(file);
    if (kind == Starter) {
        a.id.chop(a.id.endsWith(u".desktop") ? 8 : 0);
        a.file = file;
        a.name = name;
        a.exec = command;
        a.icon = icon;
        a.path = QDir(folder).exists() ? folder : QString();
        a.terminal = terminal;
        return !DesktopFile::splitCommand(command).isEmpty() && Apps::open(&a, files);
    }
    a.path = QFile::decodeName(file.left(qMax(qsizetype(1), file.lastIndexOf('/'))));
    if (!QDir(a.path).exists())
        a.path.clear();
    a.terminal = kind == Script;
    a.exec = kind == Script && plain ? QStringLiteral("/bin/sh %F") : QStringLiteral("%F");
    return kind != No && missing.isEmpty() && Apps::open(&a, QByteArrayList{file} + files);
}

int Runnable::setName(const QByteArray &file, const QString &type, const QString &name)
{
    const Runnable before = of(file, type);
    const bool starter = before.isStarter();
    if (const int error = starter ? DesktopFile::setName(file, name) : FileOps::setName(file, name.toUtf8()))
        return error;
    if (before.kind != No && before.allowed)
        if (Runnable now = of(starter ? file : file.left(file.lastIndexOf('/') + 1) + name.toUtf8(), type); !now.allowed)
            now.allow();
    return 0;
}
