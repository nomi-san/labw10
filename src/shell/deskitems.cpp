// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskitems.h"
#include "common/data.h"
#include "common/desktopfile.h"
#include "common/users.h"
#include "folderwatch.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QMimeDatabase>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

QString DeskItem::path() const { return QFile::decodeName(file); }

DeskItems *DeskItems::instance()
{
    static auto *d = new DeskItems;
    return d;
}

// If the folder has been deleted, the system names the home folder instead. Nobody wants to see all of that on the desktop.
QString DeskItems::folder()
{
    const QString named = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    return QDir(named) == QDir::home() ? QDir::homePath() + QStringLiteral("/Desktop") : QDir::cleanPath(named);
}

static QString bin() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash"); }

static void makeBin()
{
    for (const char *part : {"", "/files", "/info"}) { // only the user may look into it
        const QByteArray dir = QFile::encodeName(bin()) + part;
        if (!QDir(QFile::decodeName(dir)).exists())
            QDir().mkpath(QFile::decodeName(dir)) && chmod(dir.constData(), 0700) == 0;
    }
}

QString DeskItems::keyOf(const QByteArray &name) { return QStringLiteral("file/") + QString::fromLatin1(name.toPercentEncoding(" !$&'()+,;=@[]{}#")); }

DeskItems::DeskItems() : QObject(qApp), m_watch(new FolderWatch(this))
{
    QDir().mkpath(folder());
    connect(m_watch, &FolderWatch::changed, this, &DeskItems::reload);
    connect(m_watch, &FolderWatch::renamed, this, [this](int folder, const QByteArray &from, const QByteArray &to) {
        if (folder == 0 && !from.startsWith('.') && !to.startsWith('.'))
            Q_EMIT renamed(keyOf(from), keyOf(to));
    });
    m_later.setSingleShot(true);
    m_later.setInterval(3000);
    connect(&m_later, &QTimer::timeout, this, &DeskItems::reload);
}

const DeskItem *DeskItems::find(const QString &key) const
{
    const auto it = m_index.constFind(key);
    return it == m_index.cend() ? nullptr : &m_all[*it];
}

// Reading happens beside the main thread, because a folder can be on a slow drive, and the taskbar must not stand still for it.
void DeskItems::reload()
{
    if (m_reading) {
        m_again = true;
        return;
    }
    m_reading = true;
    makeBin();
    if (!m_watch->watch({folder(), bin() + QStringLiteral("/files")})) // again each time, in case a folder has been replaced
        m_later.start(); // it is gone, perhaps not for long
    const auto on = [](const char *key, bool usual) { return Labw10::settings().value(QLatin1StringView(key), usual).toBool(); };
    const Wanted wanted{on("desktop/computer", true), on("desktop/bin", true),
                        on("desktop/home", false) ? User::of(getuid(), false).fullName : QString()};
    QThreadPool::globalInstance()->start([self = QPointer(this), dir = QFile::encodeName(folder()), wanted] {
        const Found now = read(dir, wanted);
        QMetaObject::invokeMethod(qApp, [self, now] {
            if (!self)
                return;
            self->m_reading = false;
            if (std::exchange(self->m_again, false))
                self->reload();
            QList<DeskItem> all = now.own;
            if (now.complete)
                all += now.files;
            else // what was there before stays for the time being
                std::copy_if(self->m_all.cbegin(), self->m_all.cend(), std::back_inserter(all), [](const DeskItem &i) { return i.isFile(); });
            self->m_complete = now.complete;
            if (std::exchange(self->m_read, true) && self->m_all == all)
                return;
            self->m_all = all;
            self->m_index.clear();
            for (qsizetype i = 0; i < all.size(); ++i)
                self->m_index.insert(all[i].key, i);
            Q_EMIT self->changed();
        });
    });
}

void DeskItems::showName(const QString &key, const QString &name)
{
    if (const auto it = m_index.constFind(key); it != m_index.cend() && std::exchange(m_all[*it].name, name) != name)
        Q_EMIT changed();
}

static QByteArray beginning(const QByteArray &file)
{
    const int fd = open(file.constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return {};
    QByteArray data(4096, Qt::Uninitialized);
    data.truncate(qMax(ssize_t(0), ::read(fd, data.data(), data.size())));
    close(fd);
    return data;
}

static QString typeName(const QMimeType &t, const QString &name)
{
    if (t.name() == u"text/plain")
        return QObject::tr("Text Document");
    const QString ending = name.section(u'.', -1).toUpper();
    if (t.name().startsWith(u"image/") && name.contains(u'.'))
        return QObject::tr("%1 File").arg(ending);
    QString words = t.comment();
    if (!words.isEmpty())
        words[0] = words[0].toUpper();
    return words;
}

DeskItems::Found DeskItems::read(const QByteArray &folder, const Wanted &wanted)
{
    Found found;
    QList<DeskItem> &all = found.files;
    const auto add = [&own = found.own](DeskItem::Kind kind, const char *key, const QString &name, const QString &icon) {
        DeskItem i;
        i.kind = kind;
        i.key = QLatin1StringView(key);
        i.name = name;
        i.icon = icon;
        own << i;
    };
    if (!wanted.home.isEmpty())
        add(DeskItem::Home, "home", wanted.home, QStringLiteral("user-home"));
    if (wanted.computer)
        add(DeskItem::Computer, "computer", QObject::tr("This PC"), QStringLiteral("computer"));
    if (wanted.bin) {
        const bool empty = QDir(bin() + QStringLiteral("/files")).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        add(DeskItem::Bin, "bin", QObject::tr("Recycle Bin"), empty ? QStringLiteral("user-trash") : QStringLiteral("user-trash-full"));
    }

    const QMimeDatabase types;
    DIR *dir = opendir(folder.constData());
    if (!dir)
        return found;
    found.complete = true;
    while (const dirent *e = readdir(dir)) {
        const QByteArray name = e->d_name;
        if (name.startsWith('.'))
            continue;
        DeskItem i;
        i.file = folder + '/' + name;
        i.key = keyOf(name);
        i.name = QString::fromUtf8(name).replace(u'\n', u' ');
        struct stat s;
        if (lstat(i.file.constData(), &s))
            continue; // it has just gone
        if ((i.shortcut = S_ISLNK(s.st_mode))) {
            char to[PATH_MAX];
            if (const ssize_t n = readlink(i.file.constData(), to, sizeof to); n > 0)
                i.target = to[0] == '/' ? QByteArray(to, n) : folder + '/' + QByteArray(to, n);
            i.broken = stat(i.file.constData(), &s) != 0;
        }
        i.size = s.st_size;
        i.changed = QDateTime::fromMSecsSinceEpoch(s.st_mtim.tv_sec * 1000 + s.st_mtim.tv_nsec / 1000000);
        if (i.broken) {
            i.icon = QStringLiteral("text-x-generic");
            i.type = QObject::tr("Shortcut");
        } else if (S_ISDIR(s.st_mode)) {
            i.kind = DeskItem::Folder;
            i.icon = QStringLiteral("folder");
            i.type = QObject::tr("File folder");
            i.mime = QStringLiteral("inode/directory");
            struct statx x;
            if (!statx(AT_FDCWD, i.file.constData(), 0, STATX_BTIME, &x) && x.stx_mask & STATX_BTIME)
                i.created = QDateTime::fromSecsSinceEpoch(x.stx_btime.tv_sec);
        } else {
            QMimeType t;
            if (const QList<QMimeType> byName = types.mimeTypesForFileName(i.name); byName.size() == 1)
                t = byName.constFirst();
            else
                t = types.mimeTypeForFileNameAndData(i.name, S_ISREG(s.st_mode) ? beginning(i.file) : QByteArray());
            i.type = typeName(t, i.name);
            i.mime = t.name();
            i.icon = t.iconName() + u';' + t.genericIconName();
            i.picture = t.name().startsWith(u"image/");
            if (t.name() == u"application/x-desktop") {
                const DesktopFile::Group g = DesktopFile::read(i.path()).value(QStringLiteral("Desktop Entry"));
                const QString shown = DesktopFile::text(g, QStringLiteral("Name"));
                if (!shown.isEmpty()) {
                    i.kind = DeskItem::Starter;
                    i.shortcut = true;
                    i.name = shown;
                    i.icon = g.value(QStringLiteral("Icon"));
                    i.note = DesktopFile::text(g, QStringLiteral("Comment"));
                    i.type = QObject::tr("Shortcut");
                }
            }
        }
        all << i;
    }
    closedir(dir);

    QCollator c;
    c.setCaseSensitivity(Qt::CaseInsensitive);
    c.setNumericMode(true);
    std::sort(all.begin(), all.end(), [&c](const DeskItem &a, const DeskItem &b) {
        const bool fa = a.kind == DeskItem::Folder, fb = b.kind == DeskItem::Folder;
        if (fa != fb)
            return fa;
        const int order = c.compare(a.name, b.name);
        return order ? order < 0 : a.file < b.file;
    });
    return found;
}
