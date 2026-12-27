// SPDX-License-Identifier: GPL-2.0-or-later
#include "shortcut.h"
#include "apps.h"
#include "data.h"
#include "desktopfile.h"
#include "filetype.h"
#include "runnable.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static QString tr(const char *text) { return QCoreApplication::translate("Shortcut", text); }

Shortcut Shortcut::to(const App *app)
{
    Shortcut s;
    s.kind = Command;
    s.command = app->exec;
    s.name = app->name;
    s.icon = app->icon;
    s.folder = app->path;
    s.comment = app->comment;
    s.terminal = app->terminal;
    return s;
}

Shortcut Shortcut::to(const QString &typed)
{
    Shortcut s;
    const QString t = typed.trimmed();
    static const QRegularExpression address(QStringLiteral("^(?:[a-z][a-z0-9+.-]*://|mailto:|www\\.)"), QRegularExpression::CaseInsensitiveOption);
    const bool local = t.startsWith(u"file://", Qt::CaseInsensitive);
    if (!local && address.match(t).hasMatch()) {
        s.kind = Address;
        s.command = QUrl::fromUserInput(t).toString(QUrl::FullyEncoded);
        s.name = tr("New Internet Shortcut");
        s.icon = QStringLiteral("internet-web-browser");
        return s;
    }

    // A file or a folder, whose name may have spaces. Without a path it is looked for in one's own folder.
    const auto found = [&s](const QString &path) {
        const QFileInfo f(QDir::home(), path);
        if (path.isEmpty() || !f.exists() || (f.isFile() && f.isExecutable() && !f.fileName().endsWith(u".desktop") && Runnable::of(QFile::encodeName(f.absoluteFilePath()), FileType::of(QFile::encodeName(f.absoluteFilePath())).name()).kind != Runnable::No))
            return false;
        s.kind = File;
        s.file = QFile::encodeName(QDir::cleanPath(f.absoluteFilePath()));
        s.name = f.isRoot() ? tr("Computer") : QFileInfo(QDir::cleanPath(f.absoluteFilePath())).fileName();
        return true;
    };
    const QString full = Labw10::typed(local ? QUrl(t).toLocalFile() : t), plain = full.size() > 1 && full.startsWith(u'"') && full.endsWith(u'"') ? full.mid(1, full.size() - 2) : full;
    if (found(plain))
        return s;

    for (const App *a : Apps::instance()->all())
        if (a->name.compare(plain, Qt::CaseInsensitive) == 0 || a->id.compare(plain, Qt::CaseInsensitive) == 0)
            return to(a);
    const QStringList parts = QFileInfo(QDir::home(), plain).isExecutable() && plain.contains(u'/') ? QStringList{QFileInfo(QDir::home(), plain).absoluteFilePath()} : DesktopFile::splitCommand(DesktopFile::escaped(full));
    const auto is = [](const QString &program) { return program.contains(u'/') ? QFileInfo(program).isFile() && QFileInfo(program).isExecutable() : !QStandardPaths::findExecutable(program).isEmpty(); };
    if (parts.isEmpty() || !is(parts.first()))
        return s;
    s.kind = Command;
    s.command = DesktopFile::joinCommand(parts);
    const QString program = parts.first().section(u'/', -1);
    s.name = program;
    s.icon = QStringLiteral("application-x-executable");
    if (const App *known = Apps::instance()->byAppId(program); known && DesktopFile::splitCommand(known->exec).value(0).section(u'/', -1) == program) {
        s.name = known->name;
        s.icon = known->icon;
        s.terminal = known->terminal;
    }
    return s;
}

FileOps::Made Shortcut::make(const QByteArray &folder) const
{
    QString safe = name.trimmed();
    safe.replace(u'/', u'-');
    if (kind == Nothing || safe.isEmpty())
        return {{}, EINVAL};
    if (kind == File)
        return FileOps::makeLink(folder, safe, file);

    QString text = QStringLiteral("[Desktop Entry]\nType=%1\nName=%2\n%3=%4\n").arg(kind == Address ? QStringLiteral("Link") : QStringLiteral("Application"), DesktopFile::escaped(name.trimmed()), kind == Address ? QStringLiteral("URL") : QStringLiteral("Exec"), command);
    const auto line = [&text](const char *key, const QString &value) { text += value.isEmpty() ? QString() : QLatin1StringView(key) + u'=' + DesktopFile::escaped(value) + u'\n'; };
    line("Icon", icon);
    line("Path", this->folder);
    line("Comment", comment);
    line("Terminal", terminal ? QStringLiteral("true") : QString());

    // It gets its name only when it is complete, because the desktop looks at new files at once.
    QByteArray fresh = folder + "/.labw10-XXXXXX";
    const int fd = mkostemp(fresh.data(), O_CLOEXEC);
    if (fd < 0)
        return {{}, errno};
    const QByteArray bytes = text.toUtf8();
    fchmod(fd, 0644);
    errno = 0;
    int error = write(fd, bytes.constData(), bytes.size()) == bytes.size() ? 0 : errno ? errno : ENOSPC;
    if (close(fd) && !error)
        error = errno;
    while (safe.startsWith(u'.')) // it would be hidden
        safe.remove(0, 1);
    QByteArray last;
    for (int n = 1; !error; ++n) {
        last = FileOps::numbered(safe.isEmpty() ? QStringLiteral("Shortcut") : safe, n, true).toUtf8() + ".desktop";
        error = FileOps::setName(fresh, last);
        if (!error) {
            Runnable::of(folder + '/' + last, QStringLiteral("application/x-desktop")).allow(); // It is our own.
            return {last, 0};
        }
        if (error == EEXIST && n < 10000)
            error = 0;
    }
    unlink(fresh.constData());
    return {{}, error};
}

const App *Shortcut::installed(const Runnable &program)
{
    if (program.kind != Runnable::Program)
        return Apps::instance()->byId(program.installed);
    for (const App *a : Apps::instance()->all()) {
        const QStringList parts = DesktopFile::splitCommand(a->exec);
        if (QFile::encodeName(parts.value(0)) == program.file && std::all_of(parts.cbegin() + 1, parts.cend(), [](const QString &p) { return p.startsWith(u'%'); }))
            return a;
    }
    return nullptr;
}

const App *Shortcut::install(const Runnable &program)
{
    if (const App *a = installed(program); a || !program.allowed || (program.kind != Runnable::Starter && program.kind != Runnable::Program))
        return a;
    const QByteArray folder = QFile::encodeName(QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation));
    const QString path = QFile::decodeName(program.file), name = FileType::nameOf(program.file);
    // With the name of another program it would take the place of that one.
    QString id = name.endsWith(u".desktop") ? name.chopped(8) : name;
    for (int n = 2; Apps::instance()->byId(id); ++n)
        id = FileOps::numbered(name.endsWith(u".desktop") ? name.chopped(8) : name, n, true);
    FileOps::Made made;
    if (program.kind == Runnable::Starter) {
        made = FileOps::makeFile(folder, id + QStringLiteral(".desktop"), program.file);
    } else {
        Shortcut s;
        s.kind = Command;
        s.command = DesktopFile::joinCommand({path});
        s.name = id;
        s.icon = QStringLiteral("application-x-executable");
        s.folder = QFileInfo(path).path();
        made = s.make(folder);
    }
    if (made.error)
        return nullptr;
    Apps::instance()->refresh();
    return Apps::instance()->byId(QString::fromUtf8(made.name).chopped(8));
}
