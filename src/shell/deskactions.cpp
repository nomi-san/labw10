// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskactions.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/filemanager.h"
#include "common/mimeapps.h"
#include "deskitems.h"
#include "desktopicons.h"
#include "deskview.h"
#include "look.h"
#include "shell.h"

#include <QActionGroup>
#include <QDir>
#include <QGuiApplication>
#include <QMenu>
#include <QScreen>
#include <QSettings>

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

void DeskActions::open(const QStringList &keys)
{
    QHash<QString, const App *> usual; // by type
    QList<std::pair<const App *, QByteArrayList>> jobs;
    for (const DeskItem &i : items(keys)) {
        switch (i.kind) {
        case DeskItem::Computer: Apps::start({QStringLiteral("pcmanfm-qt"), QStringLiteral("computer:///")}); continue;
        case DeskItem::Bin: Apps::start({QStringLiteral("pcmanfm-qt"), QStringLiteral("trash:///")}); continue;
        case DeskItem::Home: FileManager::open({QFile::encodeName(QDir::homePath())}); continue;
        case DeskItem::Starter: continue; // comes with the question before running
        default: break;
        }
        if (!usual.contains(i.mime))
            usual.insert(i.mime, MimeApps::usual(i.mime));
        const App *with = usual.value(i.mime);
        auto job = std::find_if(jobs.begin(), jobs.end(), [with](const auto &j) { return j.first == with; });
        if (job == jobs.end())
            job = jobs.insert(jobs.end(), {with, {}});
        job->second << meant(i);
    }
    for (const auto &[with, files] : std::as_const(jobs))
        Apps::open(with, files);
}

void DeskActions::properties(const QStringList &keys)
{
    QByteArrayList files;
    for (const DeskItem &i : items(keys)) {
        if (i.kind == DeskItem::Computer)
            Shell::instance()->openSettings(QStringLiteral("about"));
        else if (i.kind == DeskItem::Home)
            files << QFile::encodeName(QDir::homePath());
        else if (i.isFile())
            files << i.file;
    }
    if (!files.isEmpty())
        FileManager::properties(files);
}

// --- the menus ---

static QMenu *part(QMenu *menu, const QString &title)
{
    QMenu *m = Look::lightMenu(menu);
    m->setAttribute(Qt::WA_DeleteOnClose, false);
    m->setTitle(title);
    menu->addMenu(m);
    return m;
}

void DeskActions::menuOfDesktop(QMenu *m)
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
        for (const DeskItem &i : chosen)
            files << meant(i);
        const QList<const App *> able = MimeApps::all(type);
        if (able.size() > (chosen.first().kind == DeskItem::Folder ? 1 : 0)) {
            QMenu *with = part(m, tr("Open wit&h"));
            for (const App *a : able)
                with->addAction(Apps::icon(a->icon), Look::menuText(a->name), [id = a->id, files] { Apps::open(Apps::instance()->byId(id), files); });
        }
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
    keys.isEmpty() ? menuOfDesktop(m) : menuOfIcons(m, keys);
    const QRect icon = view->areaOf(desk->current());
    Look::popUpAt(m, view, !at.isNull() ? at : !icon.isNull() && !keys.isEmpty() ? icon.center() : view->onScreen()->geometry().topLeft());
}
