// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskdrag.h"
#include "beside.h"
#include "common/desktopfile.h"
#include "common/fileclip.h"
#include "deskitems.h"
#include "desktopicons.h"
#include "deskview.h"
#include "dragpicture.h"
#include "flyout.h"
#include "look.h"
#include "start.h"

#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QGuiApplication>
#include <QMimeData>
#include <QScreen>
#include <sys/stat.h>

DeskDrag::DeskDrag(QObject *parent) : QObject(parent)
{
    m_look.setInterval(40);
    connect(&m_look, &QTimer::timeout, this, &DeskDrag::look);
}

static QByteArray folderOf(const QByteArray &file) { return file.left(qMax(qsizetype(1), file.lastIndexOf('/'))); }
static QByteArray desktop() { return QFile::encodeName(DeskItems::folder()); }

// The folder can be a link, and other programs name what it leads to.
static bool isDesktop(const QByteArray &folder)
{
    return folder == desktop() || soon([folder, desk = desktop()] {
        struct stat a, b;
        return !stat(folder.constData(), &a) && !stat(desk.constData(), &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
    });
}

void DeskDrag::begin(const QStringList &keys, const QPoint &from, Qt::MouseButton button)
{
    DesktopIcons *desk = DesktopIcons::instance();
    m_it = {keys, {}, WebDrop::Nothing, true, from, from, {}, {}};
    QList<DragPicture::Icon> icons;
    for (const QString &k : keys) {
        if (const DeskItem *i = DeskItems::instance()->find(k); i && i->isFile())
            m_it.files << FileClip::addressOf(i->file);
        if (icons.size() < 200)
            if (DeskView *v = desk->viewOf(k))
                icons.append(v->drawn(k, from));
    }
    m_inside = !m_it.files.isEmpty();
    m_possible = Qt::CopyAction | Qt::MoveAction | Qt::LinkAction;
    m_programs.clear();
    m_near.clear();
    m_links = m_thrown = m_dropped = false;

    auto *drag = new QDrag(this); // Qt deletes it.
    QMimeData *data = m_it.files.isEmpty() ? new QMimeData : FileClip::data({m_it.files, false}, true);
    data->setData(QStringLiteral("application/x-labw10-icons"), "1"); // This PC and the Recycle Bin have nothing for other programs.
    drag->setMimeData(data);
    {
        const DragPicture picture(icons, desk->viewAt(from) ? desk->viewAt(from)->devicePixelRatioF() : 1, drag);
        m_look.start();
        drag->exec(m_possible);
        m_look.stop();
    }
    m_here = false;
    if (m_dropped)
        button == Qt::RightButton && (m_action == Place || m_action == Copy || m_action == Move || m_action == Link) ? ask() : act(m_action, m_it);
    m_it.ours = false;
    set({}, Nothing);
}

// --- where it is, and what would happen ---

// Text files and photos take nothing, and neither do icons that are dragged themselves. Then it is a place on the desktop.
DeskDrag::Target DeskDrag::targetAt(const QPoint &at)
{
    if (!DesktopIcons::instance()->isShown()) // Nobody would see where they are.
        return {};
    const Target place{Target::Desktop, {}, tr("Desktop"), desktop()};
    const QString key = DesktopIcons::instance()->iconAt(at);
    const DeskItem *i = DeskItems::instance()->find(key);
    if (!i || i->broken || (m_it.ours && m_it.icons.contains(key)))
        return place;
    switch (i->kind) {
    case DeskItem::Computer: return {};
    case DeskItem::Bin: return {Target::Bin, key, i->name, {}};
    case DeskItem::Home: return {Target::Folder, key, i->name, QFile::encodeName(QDir::homePath())};
    case DeskItem::Folder: {
        const QByteArray folder = i->meant();
        return {Target::Folder, key, i->target.isEmpty() ? i->name : QString::fromUtf8(folder.mid(folder.lastIndexOf('/') + 1)), folder};
    }
    default: break;
    }
    auto program = m_programs.find(key);
    if (program == m_programs.end())
        program = m_programs.insert(key, soon([file = i->file, type = i->mime] { return Runnable::of(file, type); }));
    m_it.program = *program;
    return program->takesFiles() ? Target{Target::Program, key, i->name, {}} : place;
}

bool DeskDrag::isNear(const QByteArray &folder)
{
    const auto known = m_near.constFind(folder);
    if (known != m_near.cend())
        return *known;
    const QByteArray file = FileClip::fileOf(m_it.files.value(0));
    return *m_near.insert(folder, !file.isEmpty() && soon([file, folder] {
        struct stat from, to;
        return !stat(folderOf(file).constData(), &from) && !stat(folder.constData(), &to) && from.st_dev == to.st_dev;
    }));
}

// The rules of Windows: on the same drive files move, to another one they are copied. Ctrl copies, Shift moves, both or Alt make a
// shortcut.
DeskDrag::Action DeskDrag::actionFor(const Target &t, Qt::KeyboardModifiers keys)
{
    const bool ctrl = keys & Qt::ControlModifier, shift = keys & Qt::ShiftModifier, link = keys & Qt::AltModifier || (ctrl && shift);
    if (m_it.web != WebDrop::Nothing)
        return t.kind != Target::Desktop && t.kind != Target::Folder ? Nothing : link || m_it.web == WebDrop::Link ? Link : Copy;
    if (t.kind == Target::Nowhere || (m_it.files.isEmpty() && (t.kind != Target::Desktop || !m_it.ours)))
        return Nothing;
    if (m_it.files.isEmpty())
        return Place;
    if (m_thrown)
        return t.kind == Target::Desktop || t.kind == Target::Folder ? Move : Nothing;
    const bool move = m_possible & Qt::MoveAction, copy = m_possible & Qt::CopyAction;
    if (t.kind == Target::Program)
        return m_links ? Nothing : Open;
    if (t.kind == Target::Bin)
        return move ? ToBin : Nothing;
    if (link || m_links)
        return Link;
    const bool home = t.kind == Target::Desktop && m_inside;
    if (move && (!copy || shift || (!ctrl && (home || isNear(t.folder)))))
        return home ? Place : Move;
    return copy ? Copy : Nothing;
}

void DeskDrag::set(const Target &target, Action action)
{
    const bool placing = isPlacing();
    const QString before = this->target();
    m_it.target = target;
    m_action = action;
    if (this->target() != before)
        DesktopIcons::instance()->repaint({before, this->target()});
    if (placing || isPlacing())
        DesktopIcons::instance()->showGap();
}

void DeskDrag::enter(QDropEvent *e, const QPoint &at)
{
    if (e->source() != this) {
        m_it = {};
        m_programs.clear();
        m_near.clear();
        m_links = e->mimeData()->hasFormat(QString::fromLatin1(TileArea::format));
        m_it.web = WebDrop::of(e->mimeData());
        if (m_it.web == WebDrop::Nothing)
            m_it.files = FileClip::read(e->mimeData()).addresses;
        m_thrown = !m_it.files.isEmpty() && std::all_of(m_it.files.cbegin(), m_it.files.cend(), [](const QByteArray &a) { return a.startsWith("trash:"); });
        const QByteArray folder = folderOf(FileClip::fileOf(m_it.files.value(0)));
        m_inside = !m_it.files.isEmpty() && std::all_of(m_it.files.cbegin(), m_it.files.cend(), [&folder](const QByteArray &a) { return folderOf(FileClip::fileOf(a)) == folder; }) && isDesktop(folder);
    }
    over(e, at);
}

void DeskDrag::over(QDropEvent *e, const QPoint &at)
{
    m_here = true;
    m_it.at = at;
    m_possible = e->possibleActions();
    m_keys = e->modifiers();
    const Target t = targetAt(at);
    set(t, actionFor(t, m_keys));
    say();
    if (m_action == Nothing)
        return e->ignore();
    const Qt::DropAction wanted = m_action == Copy || m_action == Open ? Qt::CopyAction : m_action == Link ? Qt::LinkAction : Qt::MoveAction;
    e->setDropAction(m_possible & wanted ? wanted : m_possible & Qt::CopyAction ? Qt::CopyAction : e->proposedAction());
    e->accept();
}

void DeskDrag::leave()
{
    m_here = false;
    set({}, Nothing);
    say();
}

DeskActions::Goal DeskDrag::goal(const Load &it) { return {it.target.kind == Target::Desktop ? QByteArray() : it.target.folder, it.at, true}; }

void DeskDrag::drop(QDropEvent *e, const QPoint &at)
{
    over(e, at);
    m_here = false;
    Flyout::dismissAll();
    if (e->source() == this) // The rest comes when Qt is done with it.
        m_dropped = m_action != Nothing;
    else if (m_action != Nothing && m_it.web != WebDrop::Nothing)
        DeskActions::bringFromWeb(WebDrop::read(e->mimeData()), m_action == Link, goal(m_it));
    else if (m_action != Nothing)
        act(m_action, m_it);
    if (e->source() != this)
        set({}, Nothing);
}

void DeskDrag::look()
{
    const Qt::KeyboardModifiers keys = QGuiApplication::queryKeyboardModifiers();
    if (!m_here || keys == m_keys)
        return;
    m_keys = keys;
    set(m_it.target, actionFor(m_it.target, keys));
    say();
}

void DeskDrag::say()
{
    DragPicture *picture = DragPicture::current();
    if (!picture)
        return;
    if (!m_here)
        return picture->leave();
    const DeskView *view = DesktopIcons::instance()->viewAt(m_it.at);
    const int room = view ? view->onScreen()->geometry().right() - m_it.at.x() : 9999;
    switch (m_action) {
    case Nothing: return picture->say(DragPicture::No);
    case Copy: return picture->say(DragPicture::Copy, tr("Copy to %1"), m_it.target.name, room);
    case Link: return picture->say(DragPicture::Link, tr("Create link in %1"), m_it.target.name, room);
    case Open: return picture->say(DragPicture::Copy, tr("Open with %1"), m_it.target.name, room);
    default: return picture->say(DragPicture::Move, tr("Move to %1"), m_it.target.name, room);
    }
}

// --- when it is dropped ---

void DeskDrag::act(Action action, const Load &it)
{
    DesktopIcons *desk = DesktopIcons::instance();
    QStringList icons = it.icons;
    switch (action) {
    case Place:
        if (it.ours)
            return desk->shift(icons, it.from, it.at);
        for (const QByteArray &a : it.files) // from a window that shows the folder of the desktop
            icons << DeskItems::keyOf(FileClip::fileOf(a).mid(FileClip::fileOf(a).lastIndexOf('/') + 1));
        return desk->gather(icons, it.at);
    case Copy:
    case Move:
        return DeskActions::bring({it.files, action == Move}, goal(it));
    case Link:
        return DeskActions::bringLinks(it.files, goal(it));
    case ToBin:
        return DeskActions::toBin(it.files);
    case Open:
        return DeskActions::openWith(it.program, it.files);
    case Nothing:
        break;
    }
}

void DeskDrag::ask()
{
    DeskView *view = DesktopIcons::instance()->viewAt(m_it.at);
    if (!view)
        return;
    QMenu *m = Look::lightMenu(view);
    const Action usual = actionFor(m_it.target, Qt::NoModifier), move = usual == Place ? Place : Move;
    for (const auto &[action, text] : {std::pair(Copy, tr("&Copy here")), std::pair(move, tr("&Move here")), std::pair(Link, tr("Create &shortcuts here"))}) {
        QAction *a = m->addAction(text, [action, it = m_it] { act(action, it); }); // Another drag can begin before the menu is used.
        a->setEnabled(action == Place || !m_it.files.isEmpty());
        if (action == usual)
            m->setDefaultAction(a);
    }
    m->addSeparator();
    m->addAction(tr("Cancel"));
    Look::popUpAt(m, view, m_it.at);
}
