// SPDX-License-Identifier: GPL-2.0-or-later
#include "tasklist.h"
#include "canvas.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/toplevels.h"
#include "flyout.h"
#include "look.h"
#include "preview.h"
#include "shell.h"

#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <functional>

TaskButton::TaskButton(const QString &k, QWidget *parent) : QWidget(parent), key(k)
{
    setAcceptDrops(true);
    m_rest.setSingleShot(true);
    m_rest.setInterval(Preview::rest);
    connect(&m_rest, &QTimer::timeout, this, [this] {
        if (windows.size() == 1)
            windows.first()->activate();
        else
            Preview::instance()->showFor(windows, screen(), middle(), true);
    });
}

const App *TaskButton::app() const { return Apps::instance()->byAppId(key); }
QString TaskButton::name() const { return app() ? app()->name : windows.isEmpty() ? key : windows.first()->title; }
QIcon TaskButton::icon() const { return Look::appIcon(app() ? app()->icon : key); }

void TaskButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool active = m_down ? m_wasActive : std::any_of(windows.begin(), windows.end(), [](Toplevel *t) { return t->active && !t->minimized; });
    if (active)
        p.fillRect(rect(), m_down ? Look::over(Look::bar, 0x18) : m_hover ? Look::over(Look::barActive, 0x19) : Look::barActive);
    else if (m_hover)
        p.fillRect(rect(), Look::over(Look::bar, m_down ? 0x10 : 0x19));

    const Look::Dock &dock = Look::dock;
    p.drawPixmap((width() - dock.icon) / 2, (height() - dock.icon) / 2, Look::pixmap(icon(), dock.icon, devicePixelRatioF()));

    if (windows.isEmpty())
        return;
    // The line of a running program is at the edge of the screen. It has the full length when active or hovered, and it is
    // split when the program has several windows: at its end, or into two lines if the taskbar is upright.
    const int size = dock.along(this->size()), full = active || m_hover ? size : size - 8, from = (size - full) / 2;
    const auto line = [&](int at, int length, int away, int thick, const QColor &c) {
        const QColor color = m_hover ? Look::over(c, 0x19) : c;
        switch (dock.edge) {
        case Look::Edge::Left: p.fillRect(away, at, thick, length, color); break;
        case Look::Edge::Top: p.fillRect(at, away, length, thick, color); break;
        case Look::Edge::Right: p.fillRect(width() - away - thick, at, thick, length, color); break;
        default: p.fillRect(at, height() - away - thick, length, thick, color);
        }
    };
    if (windows.size() < 2) {
        line(from, full, 0, 2, Look::underline);
    } else if (dock.upright()) {
        line(from, full, 0, 1, Look::underline);
        line(from, full, 1, 1, Look::underlineGap);
        line(from, full, 2, 2, Look::underlineMore);
    } else {
        line(from, full - 9, 0, 2, Look::underline);
        line(from + full - 9, 1, 0, 2, Look::underlineGap);
        line(from + full - 8, 8, 0, 2, Look::underlineMore);
    }
}

int TaskButton::middle() const { return Look::dock.along(mapTo(window(), QPoint(width() / 2, height() / 2))); }

void TaskButton::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
    Preview::instance()->showFor(windows, screen(), middle());
}

void TaskButton::leaveEvent(QEvent *)
{
    m_hover = m_down = false;
    update();
    Preview::instance()->hideSoon();
}

void TaskButton::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::RightButton) {
        jumpList();
        return;
    }
    m_down = true;
    m_wasActive = std::any_of(windows.begin(), windows.end(), std::mem_fn(&Toplevel::wasActive)); // the click itself takes the focus
    update();
}

void TaskButton::mouseReleaseEvent(QMouseEvent *e)
{
    if (!std::exchange(m_down, false))
        return;
    update();
    if (!rect().contains(e->position().toPoint()))
        return;
    if (e->button() == Qt::MiddleButton || (e->modifiers() & Qt::ShiftModifier))
        Apps::launch(app());
    else if (e->button() == Qt::LeftButton)
        click();
}

// A button takes no files. But if they rest here, the window comes to the front, and they can be dropped there.
void TaskButton::dragEnterEvent(QDragEnterEvent *) { m_rest.start(); }

void TaskButton::dragLeaveEvent(QDragLeaveEvent *)
{
    m_rest.stop();
    Preview::instance()->hideSoon();
}

void TaskButton::click()
{
    Flyout::dismissAll();
    if (windows.isEmpty()) {
        Apps::launch(app());
    } else if (windows.size() == 1) {
        Toplevel *t = windows.first();
        Preview::instance()->hideNow();
        if (m_wasActive && !t->minimized)
            t->minimize();
        else
            t->activate();
    } else { // several windows: let the user pick one
        Preview::instance()->showFor(windows, screen(), middle(), true);
    }
}

void TaskButton::jumpList()
{
    Preview::instance()->hideNow();
    Flyout::dismissAll();
    QMenu *m = Look::darkMenu(this, true);
    const App *a = app();
    if (a) {
        for (const App::Action &act : a->actions)
            m->addAction(act.icon.isEmpty() ? QIcon() : Look::appIcon(act.icon), Look::menuText(act.name), this, [a, act] { Apps::launchAction(a, act); });
        if (!a->actions.isEmpty())
            m->addSeparator();
        m->addAction(icon(), Look::menuText(a->name), this, [a] { Apps::launch(a); });
        const QString id = a->id;
        const bool on = TaskList::isPinned(id);
        const qreal dpr = devicePixelRatioF();
        m->addAction(Labw10::symbol(on ? QStringLiteral("unpin") : QStringLiteral("pin"), 16, Qt::white, dpr),
                     on ? tr("Unpin from taskbar") : tr("Pin to taskbar"), this, [id, on] { TaskList::setPinned(id, !on); });
    }
    if (!windows.isEmpty()) {
        const QList<QPointer<Toplevel>> open(windows.begin(), windows.end());
        m->addAction(Labw10::symbol(QStringLiteral("cancel"), 16, Qt::white, devicePixelRatioF()),
                     open.size() > 1 ? tr("Close all windows") : tr("Close window"), this, [open] { for (const auto &t : open) if (t) t->close(); });
    }
    Look::popUp(m, this, middle());
}

// -------------------------------------------------------------------------------------------------

TaskList::TaskList(bool main, QWidget *parent) : QWidget(parent), m_main(main)
{
    auto *t = Toplevels::instance();
    connect(t, &Toplevels::added, this, &TaskList::rebuild);
    connect(t, &Toplevels::removed, this, [this] { QMetaObject::invokeMethod(this, &TaskList::rebuild, Qt::QueuedConnection); });
    connect(t, &Toplevels::changed, this, &TaskList::rebuild);
    connect(Apps::instance(), &Apps::changed, this, &TaskList::rebuild);
    connect(Shell::instance(), &Shell::settingsChanged, this, &TaskList::rebuild);
    rebuild();
}

QStringList TaskList::pinned()
{
    return Labw10::settings().value(QStringLiteral("taskbar/pinned"),
                                    QStringList{QStringLiteral("pcmanfm-qt"), QStringLiteral("qterminal"), QStringLiteral("featherpad")}).toStringList();
}

void TaskList::setPinned(const QString &id, bool on)
{
    QStringList l = pinned();
    l.removeIf([&](const QString &s) { return s.compare(id, Qt::CaseInsensitive) == 0; });
    if (on)
        l.append(id);
    Labw10::settings().setValue(QStringLiteral("taskbar/pinned"), l);
    Q_EMIT Shell::instance()->settingsChanged();
}

// Task Manager can be hidden while it is minimized. It has an icon in the tray then.
static bool isTuckedAway(const Toplevel *t)
{
    return t->minimized && t->appId == u"labw10-taskmgr"
        && QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/taskmgr.ini"), QSettings::IniFormat).value(QStringLiteral("hideMinimized")).toBool();
}

void TaskList::rebuild()
{
    // With several screens, the taskbars show everything, or only the windows of their screen. The main one may still show all.
    const QString which = Labw10::settings().value(QStringLiteral("taskbar/buttons"), QStringLiteral("all")).toString();
    const bool everything = which == u"all" || (which == u"mainAndOpen" && m_main);
    // One button per program: the pinned ones first, then the others in the order they were opened.
    struct Want { QString key; bool pinned; QList<Toplevel *> windows; };
    QList<Want> want;
    if (everything || m_main)
        for (const QString &id : pinned())
            if (const App *a = Apps::instance()->byId(id))
                want.append({a->id, true, {}});
    for (Toplevel *t : Toplevels::instance()->windows()) {
        if ((!everything && !t->isOn(screen(), m_main)) || isTuckedAway(t))
            continue;
        const App *a = Apps::instance()->byAppId(t->appId);
        const QString key = a ? a->id : t->appId.isEmpty() ? t->title : t->appId;
        auto it = std::find_if(want.begin(), want.end(), [&](const Want &w) { return w.key.compare(key, Qt::CaseInsensitive) == 0; });
        if (it == want.end())
            want.append({key, false, {t}});
        else
            it->windows.append(t);
    }

    QList<TaskButton *> old = std::exchange(m_buttons, {});
    for (const Want &w : std::as_const(want)) {
        auto it = std::find_if(old.begin(), old.end(), [&](TaskButton *b) { return b->key == w.key; });
        TaskButton *b = it != old.end() ? *it : new TaskButton(w.key, this);
        if (it != old.end())
            old.erase(it);
        b->pinned = w.pinned;
        b->windows = w.windows;
        b->update();
        b->show();
        m_buttons.append(b);
    }
    for (TaskButton *b : std::as_const(old)) {
        b->hide();
        b->deleteLater();
    }
    place();
}

void TaskList::resizeEvent(QResizeEvent *) { place(); }
void TaskList::moveEvent(QMoveEvent *) { tellPlaces(); }
void TaskList::showEvent(QShowEvent *)
{
    QMetaObject::invokeMethod(this, [this] { // when the taskbar has its new surface
        for (const TaskButton *b : std::as_const(m_buttons))
            for (Toplevel *t : b->windows)
                t->setButton(nullptr, {});
        tellPlaces();
    }, Qt::QueuedConnection);
}

void TaskList::place()
{
    if (m_buttons.isEmpty())
        return;
    // squeeze the buttons when they would not fit
    const Look::Dock &dock = Look::dock;
    const int step = qBound(dock.icon + 4, dock.along(size()) / int(m_buttons.size()), dock.task + Look::taskGap);
    int at = 3;
    for (TaskButton *b : std::as_const(m_buttons)) {
        b->setGeometry(QRect(dock.upright() ? QPoint(0, at) : QPoint(at, 0), dock.size(step - Look::taskGap)));
        at += step;
    }
    tellPlaces();
}

// Tells labwc where the windows are on the taskbar. A taskbar that hides itself counts as if it were there.
void TaskList::tellPlaces()
{
    wl_surface *bar = Canvas::surfaceOf(window()->windowHandle());
    if (!bar)
        return;
    for (const TaskButton *b : std::as_const(m_buttons))
        for (Toplevel *t : b->windows)
            if (t->isOn(screen(), m_main))
                t->setButton(bar, b->geometry().translated(pos()));
}
