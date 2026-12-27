// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskactions.h"
#include "beside.h"
#include "common/apps.h"
#include "common/bins.h"
#include "common/data.h"
#include "common/fileclip.h"
#include "common/filemanager.h"
#include "common/filetype.h"
#include "common/mimeapps.h"
#include "common/runnable.h"
#include "common/shortcut.h"
#include "common/undo.h"
#include "common/webdrop.h"
#include "deskitems.h"
#include "desktopicons.h"
#include "deskview.h"
#include "look.h"
#include "shell.h"
#include "start.h"
#include "tasklist.h"

#include <QActionGroup>
#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QMap>
#include <QMenu>
#include <QMimeData>
#include <QMimeDatabase>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#include <cerrno>
#include <climits>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

// The icons with these keys that are still there. Copies, because the folder can change while a menu is open.
static QList<DeskItem> items(const QStringList &keys)
{
    QList<DeskItem> all;
    for (const QString &key : keys)
        if (const DeskItem *i = DeskItems::instance()->find(key))
            all << *i;
    return all;
}

static QString nameOf(const QByteArray &file) { return QString::fromUtf8(file.mid(file.lastIndexOf('/') + 1)); }

// Everything that needs a window happens in another program.
static void inWindow(const QStringList &what) { Apps::start(QStringList{QStringLiteral("labw10-files")} + what, DeskItems::folder()); }
static QString address(const QByteArray &file) { return QString::fromLatin1(FileClip::addressOf(file)); }

// As words of a command. A very long list goes through a file that labw10-files deletes.
static QStringList listed(const QByteArrayList &addresses)
{
    const QByteArray all = addresses.join('\n');
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/labw10");
    if (QTemporaryFile f(folder + QStringLiteral("/list-XXXXXX")); all.size() > 50000 && QDir().mkpath(folder) && f.open() && f.write(all) == all.size() && f.flush()) {
        f.setAutoRemove(false);
        return {u'@' + f.fileName()};
    }
    QStringList words;
    for (const QByteArray &a : addresses)
        words << QString::fromLatin1(a);
    return words;
}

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
            strange[i.mime] << address(i.meant());
            continue;
        }
        auto job = std::find_if(jobs.begin(), jobs.end(), [with](const auto &j) { return j.first == with; });
        if (job == jobs.end())
            job = jobs.insert(jobs.end(), {with, {}});
        job->second << i.meant();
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

// What Undo needs to know about a new name
static Undo::Step renamed(const DeskItem &i, const QString &name)
{
    const qsizetype start = i.file.lastIndexOf('/') + 1;
    return i.kind == DeskItem::Starter ? Undo::Step{i.name.toUtf8(), i.file} : Undo::Step{i.file.mid(start), i.file.left(start) + name.toUtf8()};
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
        beside([i, name] {
            const int error = Runnable::setName(i.file, i.mime, name);
            if (!error)
                Undo::add(Undo::Rename, {renamed(i, name)});
            return error;
        }, [ask](int error) {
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
        QList<Undo::Step> steps;
        for (const DeskItem &i : files) {
            const QString full = &i == &files.first() ? name : nameOf(i.file), ending = i.kind == DeskItem::File ? full.mid(FileOps::stem(full, false)) : QString();
            for (int error = EEXIST; error == EEXIST;) {
                const QString next = stem + QStringLiteral(" (%1)").arg(++numbers[ending]) + (i.kind == DeskItem::Starter ? QString() : ending);
                error = Runnable::setName(i.file, i.mime, next);
                if (!error)
                    steps << renamed(i, next);
                else if (error != EEXIST)
                    failed = {error, i.name};
            }
        }
        Undo::add(Undo::Rename, steps);
        return failed;
    }, [](const Failure &f) {
        tell(QStringLiteral("name"), f);
        DeskItems::instance()->reload();
    });
}

// A shortcut to a shortcut leads to the same place, and keeps its name. A starter is one itself, so it is copied.
static FileOps::Made makeShortcut(const QByteArray &folder, const QByteArray &file)
{
    const QString name = nameOf(file);
    struct stat s;
    if (lstat(file.constData(), &s))
        return {{}, errno};
    if (S_ISLNK(s.st_mode)) {
        char to[PATH_MAX];
        const ssize_t n = readlink(file.constData(), to, sizeof to);
        return n > 0 ? FileOps::makeLink(folder, name, FileOps::clean(to[0] == '/' ? QByteArray(to, n) : file.left(file.lastIndexOf('/') + 1) + QByteArray(to, n))) : FileOps::Made{{}, errno};
    }
    if (S_ISREG(s.st_mode) && Runnable::of(file, FileType::of(file).name()).isStarter())
        return FileOps::makeFile(folder, name, file);
    return FileOps::makeLink(folder, QString(name).insert(FileOps::stem(name, S_ISDIR(s.st_mode)), DeskActions::tr(" - Shortcut")), file);
}

static QByteArray desktop() { return QFile::encodeName(DeskItems::folder()); }

// New files in a folder, one for each name. "what" is what they are if one of them does not work: "file" or "shortcut"
static void makeAll(const QStringList &names, const QByteArray &folder, const QString &what, const std::function<FileOps::Made(qsizetype)> &make)
{
    beside([names, folder, make] {
        QByteArrayList made;
        QList<Undo::Step> steps;
        Failure failed;
        for (qsizetype n = 0; n < names.size(); ++n) {
            const FileOps::Made m = make(n);
            if (m.error) {
                failed = {m.error, names[n]};
                continue;
            }
            made << m.name;
            steps << Undo::Step{{}, folder + '/' + m.name};
        }
        Undo::add(Undo::New, steps);
        return std::pair(made, failed);
    }, [folder, what](const std::pair<QByteArrayList, Failure> &done) {
        tell(what, done.second);
        if (folder == desktop())
            DesktopIcons::instance()->arrived(done.first);
    });
}

static void makeShortcuts(const QList<QByteArray> &files, const QByteArray &folder)
{
    QStringList names;
    for (const QByteArray &file : files)
        names << nameOf(file);
    makeAll(names, folder, QStringLiteral("shortcut"), [files, folder](qsizetype n) { return makeShortcut(folder, files[n]); });
}

void DeskActions::link(const QStringList &keys)
{
    QList<QByteArray> files;
    for (const DeskItem &i : items(keys))
        if (i.isFile() && i.kind != DeskItem::Starter)
            files << i.file;
    DesktopIcons::instance()->expect({});
    makeShortcuts(files, desktop());
}

void DeskActions::make(const QPoint &at, const QString &what, const QString &name, const Making &how)
{
    beside([how, name, folder = desktop()] {
        const FileOps::Made made = how(folder, name);
        if (!made.error)
            Undo::add(Undo::New, {{{}, folder + '/' + made.name}});
        return made;
    }, [at, what, name](const FileOps::Made &made) {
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

// --- the clipboard ---

DeskActions::DeskActions(QObject *parent) : QObject(parent)
{
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (!QGuiApplication::clipboard()->ownsClipboard())
            mark({});
    });
}

void DeskActions::mark(const QSet<QString> &cut)
{
    const QSet<QString> before = std::exchange(m_cut, cut);
    DesktopIcons::instance()->repaint((before - cut) + (cut - before));
}

void DeskActions::copy(const QStringList &keys, bool cut)
{
    FileClip::Files files{{}, cut};
    QSet<QString> all;
    for (const DeskItem &i : items(keys))
        if (i.isFile()) {
            files.addresses << FileClip::addressOf(i.file);
            all << i.key;
        }
    if (all.isEmpty())
        return;
    QGuiApplication::clipboard()->setMimeData(FileClip::data(files));
    mark(cut ? all : QSet<QString>());
}

bool DeskActions::forgetCut()
{
    if (m_cut.isEmpty())
        return false;
    QGuiApplication::clipboard()->clear();
    mark({});
    return true;
}

// While the focus goes back from a menu to the desktop, the program that has the files cannot be asked for them.
template <typename Then>
static void withClipboard(Then then, int tries = 10)
{
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (const FileClip::Files files = FileClip::read(data); !files.addresses.isEmpty())
        then(files);
    else if (FileClip::holds(data) && tries)
        QTimer::singleShot(30, qApp, [then, tries] { withClipboard(then, tries - 1); });
}

void DeskActions::bring(const FileClip::Files &files, const Goal &to)
{
    if (to.folder.isEmpty())
        DesktopIcons::instance()->expect(to.at, to.dropped);
    inWindow(QStringList{files.cut ? QStringLiteral("move") : QStringLiteral("copy"), address(to.folder.isEmpty() ? desktop() : to.folder)} + listed(files.addresses));
}

void DeskActions::bringLinks(const QByteArrayList &addresses, const Goal &to)
{
    QList<QByteArray> files;
    for (const QByteArray &a : addresses)
        if (const QByteArray file = FileClip::fileOf(a); !file.isEmpty())
            files << file;
    if (to.folder.isEmpty())
        DesktopIcons::instance()->expect(to.at, to.dropped);
    makeShortcuts(files, to.folder.isEmpty() ? desktop() : to.folder);
}

void DeskActions::bringFromWeb(const WebDrop &what, bool link, const Goal &to)
{
    const QByteArray folder = to.folder.isEmpty() ? desktop() : to.folder;
    if (to.folder.isEmpty())
        DesktopIcons::instance()->expect(to.at, to.dropped);
    if (!link && (!what.picture.isEmpty() || !what.file.isEmpty()))
        return makeAll({what.name}, folder, QStringLiteral("file"), [what, folder](qsizetype) { return what.file.isEmpty() ? FileOps::makeFileWith(folder, what.name, what.picture) : FileOps::makeFile(folder, what.name, what.file); });
    Shortcut s = Shortcut::to(what.address);
    if (s.kind != Shortcut::Address)
        return DesktopIcons::instance()->arrived({});
    const QUrl address(what.address);
    s.name = !what.title.isEmpty() ? what.title : !address.fileName().isEmpty() ? address.fileName() : address.host();
    makeAll({s.name}, folder, QStringLiteral("shortcut"), [s, folder](qsizetype) { return s.make(folder); });
}

void DeskActions::toBin(const QByteArrayList &addresses) { inWindow(QStringList{QStringLiteral("bin")} + listed(addresses)); }

void DeskActions::openWith(const Runnable &program, const QByteArrayList &addresses)
{
    QByteArrayList files;
    for (const QByteArray &a : addresses)
        if (const QByteArray file = FileClip::fileOf(a); !file.isEmpty())
            files << file;
    if (!files.isEmpty() && (!program.allowed || !program.start(files)))
        inWindow(QStringList{QStringLiteral("run"), address(program.file)} + listed(addresses));
}

void DeskActions::paste(const QPoint &at, const QByteArray &folder)
{
    withClipboard([this, at, folder](const FileClip::Files &files) {
        bring(files, {folder, at});
        if (files.cut) { // They can be moved only once.
            QGuiApplication::clipboard()->clear();
            mark({});
        }
    });
}

void DeskActions::pasteLinks(const QPoint &at)
{
    withClipboard([at](const FileClip::Files &files) { bringLinks(files.addresses, {{}, at}); });
}

void DeskActions::remove(const QStringList &keys, bool forGood)
{
    QByteArrayList files;
    for (const DeskItem &i : items(keys))
        if (i.isFile())
            files << FileClip::addressOf(i.file);
    if (!files.isEmpty())
        forGood ? inWindow(QStringList{QStringLiteral("delete")} + listed(files)) : toBin(files);
}

void DeskActions::undo() { inWindow({QStringLiteral("undo")}); }

// --- the menus ---

// Folders and programs can be on Start, and programs on the taskbar as well.
static void addPins(QMenu *m, const DeskItem &i)
{
    const auto add = [m](bool pinned, const QString &pin, const QString &unpin, auto set) { m->addAction(pinned ? unpin : pin, [set, pinned] { set(!pinned); }); };
    const QString toStart = DeskActions::tr("&Pin to Start"), fromStart = DeskActions::tr("Un&pin from Start");
    const QString place = i.kind == DeskItem::Computer ? QStringLiteral("computer:///") : i.kind == DeskItem::Bin ? QStringLiteral("trash:///")
        : i.kind == DeskItem::Home ? address(QFile::encodeName(QDir::homePath())) : i.kind == DeskItem::Folder ? address(i.meant()) : QString();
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
    turn(view, tr("Al&ign icons to grid"), desk->isAligned(), &DesktopIcons::setAligned);
    view->addSeparator();
    turn(view, tr("Show &desktop icons"), desk->isShown(), &DesktopIcons::setShown);
    QMenu *sort = part(m, tr("S&ort by"));
    for (const auto &[order, text] : {std::pair(DesktopIcons::Name, tr("Name")), std::pair(DesktopIcons::Size, tr("Size")), std::pair(DesktopIcons::Type, tr("Item type")), std::pair(DesktopIcons::Date, tr("Date modified"))})
        sort->addAction(text, desk, [desk, order] { desk->sortBy(order); });
    m->addAction(tr("R&efresh"), DeskItems::instance(), &DeskItems::reload);
    m->addSeparator();
    const bool files = FileClip::holds(QGuiApplication::clipboard()->mimeData());
    m->addAction(tr("&Paste"), this, [this, at] { paste(at); })->setEnabled(files);
    m->addAction(tr("Paste &shortcut"), this, [this, at] { pasteLinks(at); })->setEnabled(files);
    if (const auto last = soon([] { return Undo::last(); })) {
        const QString what = *last == Undo::Rename ? tr("Rename") : *last == Undo::Copy ? tr("Copy") : *last == Undo::Move ? tr("Move") : *last == Undo::Bin ? tr("Delete") : tr("New");
        m->addAction(tr("&Undo %1").arg(what) + QStringLiteral("\tCtrl+Z"), this, &DeskActions::undo);
    }
    m->addSeparator();
    if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier) {
        m->addAction(tr("Open terminal &here"), [] { Apps::start({Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString()}, DeskItems::folder()); });
        m->addSeparator();
    }
    QMenu *fresh = part(m, tr("Ne&w"));
    fresh->addAction(QIcon::fromTheme(QStringLiteral("folder")), tr("&Folder"), this, [this, at] { make(at, QStringLiteral("folder"), tr("New folder"), &FileOps::makeFolder); });
    fresh->addAction(QIcon::fromTheme(QStringLiteral("link"), QIcon::fromTheme(QStringLiteral("emblem-symbolic-link"))), tr("&Shortcut"), [at] {
        DesktopIcons::instance()->expect(at);
        inWindow({QStringLiteral("new-shortcut"), address(desktop())});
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
    if (one && one->kind == DeskItem::Bin)
        m->addAction(tr("Empty Recycle &Bin"), [] { inWindow({QStringLiteral("empty-bin")}); })->setEnabled(soon([] { return std::optional(!Bins::all().isEmpty()); }).value_or(true));

    if (one && one->kind == DeskItem::Folder && QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
        m->addAction(tr("Open terminal &here"), [dir = QFile::decodeName(one->meant())] { Apps::start({Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString()}, dir); });
    if (one && !one->target.isEmpty() && !one->broken)
        m->addAction(tr("Open file locat&ion"), [file = one->meant()] { FileManager::show({file}); });

    // As in Windows, folders have this only if there is a choice.
    const QString type = chosen.isEmpty() ? QString() : chosen.first().mime;
    if (!type.isEmpty() && every([&type](const DeskItem &i) { return i.mime == type && !i.broken && (i.kind == DeskItem::File || i.kind == DeskItem::Folder); })) {
        QByteArrayList files;
        QStringList ask{QStringLiteral("open-with")};
        for (const DeskItem &i : chosen) {
            files << i.meant();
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
        m->addAction(tr("Cu&t"), this, [this, keys] { copy(keys, true); });
        m->addAction(tr("&Copy"), this, [this, keys] { copy(keys, false); });
        if (one && one->kind == DeskItem::Folder && FileClip::holds(QGuiApplication::clipboard()->mimeData()))
            m->addAction(tr("&Paste"), this, [this, folder = one->meant()] { paste({}, folder); });
        m->addSeparator();
        if (every([](const DeskItem &i) { return i.kind != DeskItem::Starter; }))
            m->addAction(tr("Create &shortcut"), this, [this, keys] { link(keys); });
        m->addAction(tr("&Delete"), this, [this, keys] { remove(keys, QGuiApplication::keyboardModifiers() & Qt::ShiftModifier); });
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
