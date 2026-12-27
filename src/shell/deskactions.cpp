// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskactions.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/filemanager.h"
#include "common/mimeapps.h"
#include "common/runnable.h"
#include "common/shortcut.h"
#include "common/thumbs.h"
#include "deskitems.h"
#include "desktopicons.h"
#include "deskview.h"
#include "look.h"
#include "shell.h"
#include "start.h"
#include "tasklist.h"

#include <QActionGroup>
#include <QDir>
#include <QGuiApplication>
#include <QMap>
#include <QMenu>
#include <QMimeDatabase>
#include <QScreen>
#include <QSemaphore>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <cerrno>
#include <memory>
#include <thread>

// The icons with these keys that are still there. Copies, because the folder can change while a menu is open.
static QList<DeskItem> items(const QStringList &keys)
{
    QList<DeskItem> all;
    for (const QString &key : keys)
        if (const DeskItem *i = DeskItems::instance()->find(key))
            all << *i;
    return all;
}

// A shortcut stands for what it leads to.
static QByteArray meant(const DeskItem &i)
{
    if (i.target.isEmpty())
        return i.file;
    const QString text = QString::fromUtf8(i.target);
    return text.toUtf8() == i.target ? QDir::cleanPath(text).toUtf8() : i.target;
}

static QString nameOf(const QByteArray &file) { return QString::fromUtf8(file.mid(file.lastIndexOf('/') + 1)); }

// Files can lie on a slow drive, and the taskbar must not wait for it.
template <typename Work, typename Then>
static void beside(Work work, Then then)
{
    QThreadPool::globalInstance()->start([work, then] {
        const auto result = work();
        QMetaObject::invokeMethod(qApp, [then, result] { then(result); });
    });
}

// The answer, or an empty one if it does not come at once: a menu cannot wait for it either.
template <typename Work>
static auto soon(Work work)
{
    struct Answer { decltype(work()) it; QSemaphore there; };
    const auto answer = std::make_shared<Answer>();
    std::thread([answer, work] { answer->it = work(); answer->there.release(); }).detach();
    return answer->there.tryAcquire(1, 200) ? answer->it : decltype(work())();
}

// Everything that needs a window happens in another program.
static void inWindow(const QStringList &what) { Apps::start(QStringList{QStringLiteral("labw10-files")} + what, DeskItems::folder()); }
static QString address(const QByteArray &file) { return QString::fromLatin1(Thumbs::address(file)); }

// What did not work, and with which file. No error, no message.
using Failure = std::pair<int, QString>;
static void tell(const QString &what, const Failure &f)
{
    if (f.first)
        inWindow({QStringLiteral("failed"), what, QString::number(f.first), f.second});
}

// Files that run something do so, the others are opened by their usual programs, each of which gets all of its files at once.
static void open(const QList<DeskItem> &files, const QList<Runnable> &runnable)
{
    QHash<QString, const App *> usual; // by type
    QList<std::pair<const App *, QByteArrayList>> jobs;
    QMap<QString, QStringList> strange; // by type: nobody knows how to open them
    for (qsizetype n = 0; n < files.size(); ++n) {
        const DeskItem &i = files[n];
        const Runnable &r = runnable[n];
        if (i.broken) {
            inWindow({QStringLiteral("lost"), address(i.file)});
            continue;
        }
        if (!usual.contains(i.mime))
            usual.insert(i.mime, MimeApps::usual(i.mime));
        const App *with = usual.value(i.mime);
        if (r.kind == Runnable::Guest ? Runnable::isRunner(with) : r.kind != Runnable::No) {
            if (!r.allowed || !r.start())
                inWindow({QStringLiteral("run"), address(i.file)}); // asks, or says why it did not start
            continue;
        }
        if (!with) {
            strange[i.mime] << address(meant(i));
            continue;
        }
        auto job = std::find_if(jobs.begin(), jobs.end(), [with](const auto &j) { return j.first == with; });
        if (job == jobs.end())
            job = jobs.insert(jobs.end(), {with, {}});
        job->second << meant(i);
    }
    for (const auto &[with, all] : std::as_const(jobs))
        Apps::open(with, all);
    for (const QStringList &all : std::as_const(strange))
        inWindow(QStringList{QStringLiteral("open-with")} + all);
}

void DeskActions::open(const QStringList &keys)
{
    QList<DeskItem> files;
    for (const DeskItem &i : items(keys)) {
        if (i.kind == DeskItem::Computer)
            Apps::start({QStringLiteral("pcmanfm-qt"), QStringLiteral("computer:///")});
        else if (i.kind == DeskItem::Bin)
            Apps::start({QStringLiteral("pcmanfm-qt"), QStringLiteral("trash:///")});
        else if (i.kind == DeskItem::Home)
            FileManager::open({QFile::encodeName(QDir::homePath())});
        else
            files << i;
    }
    if (files.isEmpty())
        return;
    beside([files] {
        QList<Runnable> all;
        for (const DeskItem &i : files)
            all << Runnable::of(i.file, i.mime);
        return all;
    }, [files](const QList<Runnable> &all) { ::open(files, all); });
}

void DeskActions::rename(const QStringList &keys, const QString &name)
{
    QList<DeskItem> files = items(keys);
    files.removeIf([](const DeskItem &i) { return !i.isFile(); });
    if (files.isEmpty())
        return;
    if (files.size() == 1) {
        const DeskItem i = files.first();
        const QString before = nameOf(i.file);
        const auto ending = [&i](const QString &n) { return n.mid(FileOps::stem(n, i.kind == DeskItem::Folder)); };
        const QStringList ask{QStringLiteral("rename"), address(i.file), name};
        if (i.kind != DeskItem::Starter && ((!ending(before).isEmpty() && ending(before).compare(ending(name), Qt::CaseInsensitive)) || (name.startsWith(u'.') && !before.startsWith(u'.'))))
            return inWindow(ask);
        DeskItems::instance()->showName(i.key, name);
        beside([i, name] { return Runnable::setName(i.file, i.mime, name); }, [ask](int error) {
            if (error)
                inWindow(ask); // tries it again and says what is wrong
            DeskItems::instance()->reload();
        });
        return;
    }
    beside([files, name] {
        const QString stem = name.left(FileOps::stem(name, files.first().kind == DeskItem::Folder));
        QHash<QString, int> numbers; // by extension. Each one keeps its own, except for the first one if another was typed.
        Failure failed;
        for (const DeskItem &i : files) {
            const QString full = &i == &files.first() ? name : nameOf(i.file), ending = i.kind == DeskItem::File ? full.mid(FileOps::stem(full, false)) : QString();
            for (int error = EEXIST; error == EEXIST;) {
                const QString next = stem + QStringLiteral(" (%1)").arg(++numbers[ending]);
                error = Runnable::setName(i.file, i.mime, i.kind == DeskItem::Starter ? next : next + ending);
                if (error && error != EEXIST)
                    failed = {error, i.name};
            }
        }
        return failed;
    }, [](const Failure &f) {
        tell(QStringLiteral("name"), f);
        DeskItems::instance()->reload();
    });
}

void DeskActions::link(const QStringList &keys)
{
    QList<DeskItem> files = items(keys);
    files.removeIf([](const DeskItem &i) { return !i.isFile() || i.kind == DeskItem::Starter; });
    beside([files, folder = QFile::encodeName(DeskItems::folder())] {
        Failure failed;
        for (const DeskItem &i : files) {
            // A shortcut to a shortcut leads to the same place, and keeps its name.
            const QString name = nameOf(i.file), wanted = i.target.isEmpty() ? QString(name).insert(FileOps::stem(name, i.kind == DeskItem::Folder), tr(" - Shortcut")) : name;
            if (const int error = FileOps::makeLink(folder, wanted, meant(i)).error)
                failed = {error, wanted};
        }
        return failed;
    }, [](const Failure &f) {
        tell(QStringLiteral("shortcut"), f);
        DeskItems::instance()->reload();
    });
}

void DeskActions::make(const QPoint &at, const QString &what, const QString &name, const Making &how)
{
    beside([how, name, folder = QFile::encodeName(DeskItems::folder())] { return how(folder, name); }, [at, what, name](const FileOps::Made &made) {
        tell(what, {made.error, name});
        if (!made.error)
            DesktopIcons::instance()->welcome(DeskItems::keyOf(made.name), at);
    });
}

void DeskActions::properties(const QStringList &keys)
{
    QByteArrayList files;
    for (const DeskItem &i : items(keys)) {
        if (i.kind == DeskItem::Computer)
            Shell::instance()->openSettings(QStringLiteral("about"));
        else if (i.kind == DeskItem::Home)
            files << QFile::encodeName(QDir::homePath());
        else if (i.shortcut)
            inWindow({QStringLiteral("shortcut"), address(i.file)});
        else if (i.isFile())
            files << i.file;
    }
    if (!files.isEmpty())
        FileManager::properties(files);
}

// --- the menus ---

// Folders and programs can be on Start, and programs on the taskbar as well.
static void addPins(QMenu *m, const DeskItem &i)
{
    const auto add = [m](bool pinned, const QString &pin, const QString &unpin, auto set) { m->addAction(pinned ? unpin : pin, [set, pinned] { set(!pinned); }); };
    const QString toStart = DeskActions::tr("&Pin to Start"), fromStart = DeskActions::tr("Un&pin from Start");
    const QString place = i.kind == DeskItem::Computer ? QStringLiteral("computer:///") : i.kind == DeskItem::Bin ? QStringLiteral("trash:///")
        : i.kind == DeskItem::Home ? address(QFile::encodeName(QDir::homePath())) : i.kind == DeskItem::Folder ? address(meant(i)) : QString();
    if (!place.isEmpty())
        return add(TileArea::instance()->isPinned(place), toStart, fromStart, [place](bool on) { TileArea::instance()->setPinned(place, on); });

    const Runnable r = i.broken ? Runnable() : soon([file = i.file, type = i.mime] { return Runnable::of(file, type); });
    if (!r.allowed || (r.kind != Runnable::Starter && r.kind != Runnable::Program)) // The others have to ask first.
        return;
    const App *known = Shortcut::installed(r);
    add(known && TileArea::instance()->isPinned(known->id), toStart, fromStart, [r](bool on) {
        if (const App *a = Shortcut::install(r))
            TileArea::instance()->setPinned(a->id, on);
    });
    add(known && TaskList::isPinned(known->id), DeskActions::tr("Pin to tas&kbar"), DeskActions::tr("Unpin from tas&kbar"), [r](bool on) {
        if (const App *a = Shortcut::install(r))
            TaskList::setPinned(a->id, on);
    });
}

static QMenu *part(QMenu *menu, const QString &title)
{
    QMenu *m = Look::lightMenu(menu);
    m->setAttribute(Qt::WA_DeleteOnClose, false);
    m->setTitle(title);
    menu->addMenu(m);
    return m;
}

void DeskActions::menuOfDesktop(QMenu *m, const QPoint &at)
{
    DesktopIcons *desk = DesktopIcons::instance();
    QMenu *view = part(m, tr("&View"));
    auto *sizes = new QActionGroup(view);
    for (const auto &[size, text] : {std::pair(96, tr("La&rge icons")), std::pair(48, tr("&Medium icons")), std::pair(32, tr("Small ico&ns"))}) {
        QAction *a = view->addAction(text, desk, [desk, size] { desk->setSize(size); });
        a->setCheckable(true);
        a->setChecked(desk->size() == size);
        sizes->addAction(a);
    }
    const auto turn = [desk](QMenu *in, const QString &text, bool on, void (DesktopIcons::*set)(bool)) {
        QAction *a = in->addAction(text, desk, [desk, on, set] { (desk->*set)(!on); });
        a->setCheckable(true);
        a->setChecked(on);
    };
    view->addSeparator();
    turn(view, tr("&Auto arrange icons"), desk->isAutoArranged(), &DesktopIcons::setAutoArranged);
    view->addSeparator();
    turn(view, tr("Show &desktop icons"), desk->isShown(), &DesktopIcons::setShown);
    QMenu *sort = part(m, tr("S&ort by"));
    for (const auto &[order, text] : {std::pair(DesktopIcons::Name, tr("Name")), std::pair(DesktopIcons::Size, tr("Size")), std::pair(DesktopIcons::Type, tr("Item type")), std::pair(DesktopIcons::Date, tr("Date modified"))})
        sort->addAction(text, desk, [desk, order] { desk->sortBy(order); });
    m->addAction(tr("R&efresh"), DeskItems::instance(), &DeskItems::reload);
    m->addSeparator();
    if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier) {
        m->addAction(tr("Open terminal &here"), [] { Apps::start({Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString()}, DeskItems::folder()); });
        m->addSeparator();
    }
    QMenu *fresh = part(m, tr("Ne&w"));
    fresh->addAction(QIcon::fromTheme(QStringLiteral("folder")), tr("&Folder"), this, [this, at] { make(at, QStringLiteral("folder"), tr("New folder"), &FileOps::makeFolder); });
    fresh->addAction(QIcon::fromTheme(QStringLiteral("link"), QIcon::fromTheme(QStringLiteral("emblem-symbolic-link"))), tr("&Shortcut"), [at] {
        inWindow({QStringLiteral("new-shortcut"), address(QFile::encodeName(DeskItems::folder())), QStringLiteral("%1,%2").arg(at.x()).arg(at.y())});
    });
    fresh->addSeparator();
    const auto iconOf = [types = QMimeDatabase()](const QString &file) {
        const QMimeType t = types.mimeTypeForFile(file, QMimeDatabase::MatchExtension);
        return QIcon::fromTheme(t.iconName(), QIcon::fromTheme(t.genericIconName(), QIcon::fromTheme(QStringLiteral("text-x-generic"))));
    };
    fresh->addAction(iconOf(QStringLiteral("x.txt")), tr("Text Document"), this, [this, at] {
        make(at, QStringLiteral("file"), tr("New Text Document.txt"), [](const QByteArray &folder, const QString &name) { return FileOps::makeFile(folder, name); });
    });
    // Own templates. Without a folder for them the system names the home folder.
    if (const QString dir = QStandardPaths::writableLocation(QStandardPaths::TemplatesLocation); QDir(dir) != QDir::home())
        for (const QString &file : QDir(dir).entryList(QDir::Files, QDir::Name | QDir::IgnoreCase).mid(0, 30))
            fresh->addAction(iconOf(file), Look::menuText(file.left(FileOps::stem(file, false))), this, [this, at, dir, file] {
                make(at, QStringLiteral("file"), file, [dir](const QByteArray &folder, const QString &name) { return FileOps::makeFile(folder, name, QFile::encodeName(dir + u'/' + name)); });
            });
    m->addSeparator();
    m->addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-display")), tr("&Display settings"), [] { Shell::instance()->openSettings(QStringLiteral("display")); });
    m->addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-theme")), tr("Pe&rsonalize"), [] { Shell::instance()->openSettings(QStringLiteral("background")); });
}

void DeskActions::menuOfIcons(QMenu *m, const QStringList &keys)
{
    const QList<DeskItem> chosen = items(keys);
    const DeskItem *one = chosen.size() == 1 ? &chosen.first() : nullptr;
    const auto every = [&chosen](auto what) { return std::all_of(chosen.cbegin(), chosen.cend(), what); };
    m->setDefaultAction(m->addAction(tr("&Open"), this, [this, keys] { open(keys); }));

    if (one && one->kind == DeskItem::Folder && QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
        m->addAction(tr("Open terminal &here"), [dir = QFile::decodeName(meant(*one))] { Apps::start({Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString()}, dir); });
    if (one && !one->target.isEmpty() && !one->broken)
        m->addAction(tr("Open file locat&ion"), [file = meant(*one)] { FileManager::show({file}); });

    // As in Windows, folders have this only if there is a choice.
    const QString type = chosen.isEmpty() ? QString() : chosen.first().mime;
    if (!type.isEmpty() && every([&type](const DeskItem &i) { return i.mime == type && !i.broken && (i.kind == DeskItem::File || i.kind == DeskItem::Folder); })) {
        QByteArrayList files;
        QStringList ask{QStringLiteral("open-with")};
        for (const DeskItem &i : chosen) {
            files << meant(i);
            ask << address(files.last());
        }
        const QList<const App *> able = MimeApps::all(type);
        if (able.size() > (chosen.first().kind == DeskItem::Folder ? 1 : 0)) {
            QMenu *with = part(m, tr("Open wit&h"));
            for (const App *a : able)
                with->addAction(Apps::icon(a->icon), Look::menuText(a->name), [id = a->id, files] { Apps::open(Apps::instance()->byId(id), files); });
            with->addSeparator();
            with->addAction(tr("&Choose another app"), [ask] { inWindow(ask); });
        } else if (chosen.first().kind != DeskItem::Folder) {
            m->addAction(tr("Open wit&h..."), [ask] { inWindow(ask); });
        }
    }

    if (one)
        addPins(m, *one);

    if (every([](const DeskItem &i) { return i.isFile(); })) {
        m->addSeparator();
        if (every([](const DeskItem &i) { return i.kind != DeskItem::Starter; }))
            m->addAction(tr("Create &shortcut"), this, [this, keys] { link(keys); });
        m->addAction(tr("Rena&me"), DesktopIcons::instance(), [first = keys.contains(DesktopIcons::instance()->current()) ? DesktopIcons::instance()->current() : keys.first()] { DesktopIcons::instance()->rename(first); });
    }
    if (every([](const DeskItem &i) { return i.kind != DeskItem::Bin; })) {
        m->addSeparator();
        m->addAction(tr("P&roperties"), this, [this, keys] { properties(keys); });
    }
}

void DeskActions::menu(DeskView *view, const QPoint &at)
{
    const DesktopIcons *desk = DesktopIcons::instance();
    const QStringList keys = desk->chosen();
    QMenu *m = Look::lightMenu(view);
    const QRect icon = view->areaOf(desk->current());
    const QPoint place = !at.isNull() ? at : !icon.isNull() && !keys.isEmpty() ? icon.center() : view->onScreen()->geometry().topLeft();
    keys.isEmpty() ? menuOfDesktop(m, place) : menuOfIcons(m, keys);
    Look::popUpAt(m, view, place);
}
