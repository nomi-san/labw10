// SPDX-License-Identifier: GPL-2.0-or-later
#include "tasklist.h"
#include "canvas.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/effects.h"
#include "common/frames.h"
#include "common/toplevels.h"
#include "flyout.h"
#include "look.h"
#include "preview.h"
#include "shell.h"

#include <QAbstractAnimation>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QtMath>
#include <functional>

class TaskButton::Clock : public QAbstractAnimation
{
public:
    explicit Clock(TaskButton *b) : QAbstractAnimation(b), m_button(b) {}
    int duration() const override { return -1; } // until nothing moves any more

protected:
    void updateCurrentTime(int) override
    {
        m_button->update();
        auto &all = m_button->m_motions;
        if (std::any_of(std::begin(all), std::end(all), [this](const Motion &m) { return m_button->isMoving(m); }))
            return;
        for (Motion &m : all) // the next clock begins at 0 again
            m.length = 0;
        m_button->m_clock = nullptr;
        stop();
    }

private:
    TaskButton *const m_button;
};

TaskButton::TaskButton(const QString &k, QWidget *parent) : QWidget(parent), key(k)
{
    m_motions[Icon].to = 1;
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

void TaskButton::turn(Part part, bool on, int length)
{
    Motion &m = m_motions[part];
    if (m.to == on)
        return;
    if (!isVisible() || !Effects::on(Effects::Taskbar))
        length = 0;
    if (length && !m_clock)
        m_clock = new Clock(this);
    m = {progress(part), qreal(on), m_clock ? m_clock->currentTime() : 0, length};
    if (!length)
        return;
    Frames::after(window()->windowHandle());
    m_clock->start(QAbstractAnimation::DeleteWhenStopped); // nothing happens if it is running
}

bool TaskButton::isMoving(const Motion &m) const { return m_clock && m.length && m_clock->currentTime() < m.start + m.length; }

qreal TaskButton::progress(Part part) const
{
    const Motion &m = m_motions[part];
    if (!isMoving(m))
        return m.to;
    const qreal x = qreal(m_clock->currentTime() - m.start) / m.length;
    return m.from + (m.to - m.from) * (part == Icon || part == Light ? x : qSin(x * M_PI_2));
}

void TaskButton::appear()
{
    m_motions[Icon].to = 0;
    turn(Icon, true, 185);
}

void TaskButton::refresh()
{
    const bool active = m_down ? m_wasActive : std::any_of(windows.begin(), windows.end(), [](Toplevel *t) { return t->active && !t->minimized; });
    turn(Highlight, active, 90);
    turn(Line, active || m_hover, 80);
    turn(Light, m_hover, m_hover ? 0 : 90);
    update();
}

void TaskButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const Look::Dock &dock = Look::dock;
    const qreal size = dock.along(this->size()), dpr = devicePixelRatioF(), highlight = progress(Highlight), line = progress(Line);
    const int light = qRound(0x19 * progress(Light));
    const auto whole = [dpr](qreal v) { return qCeil(v * dpr - 0.01) / dpr; }; // pixels
    // Everything grows out of the edge of the screen.
    const auto fill = [&](qreal from, qreal length, qreal away, qreal thick, const QColor &c) {
        switch (dock.edge) {
        case Look::Edge::Left: p.fillRect(QRectF(away, from, thick, length), c); break;
        case Look::Edge::Top: p.fillRect(QRectF(from, away, length, thick), c); break;
        case Look::Edge::Right: p.fillRect(QRectF(width() - away - thick, from, thick, length), c); break;
        default: p.fillRect(QRectF(from, height() - away - thick, length, thick), c);
        }
    };
    // Several windows look like two buttons, one behind the other.
    const bool several = windows.size() > 1, behind = several && !dock.upright();
    const auto weaker = [](const QColor &c, int percent) {
        const auto mix = [percent](int from, int to) { return from + (to - from) * percent / 100; };
        return QColor(mix(Look::bar.red(), c.red()), mix(Look::bar.green(), c.green()), mix(Look::bar.blue(), c.blue()));
    };
    const auto face = [&](qreal in, qreal thick, const QColor &c) {
        fill(in, size - 2 * in - (behind ? 4 : 0), 0, thick, c);
        if (behind) {
            fill(size - in - 4, 1, 0, thick, weaker(c, 43));
            fill(size - in - 3, 3, 0, thick, weaker(c, 72));
        }
    };
    if (light && highlight < 1)
        face(0, dock.thick, Look::over(Look::bar, m_down ? 0x10 : light));
    if (highlight > 0)
        face(whole(4 * (1 - highlight)), whole(2 + (dock.thick - 2) * highlight), m_down ? Look::over(Look::bar, 0x18) : Look::over(Look::barActive, light));

    p.setOpacity(progress(Icon));
    p.drawPixmap((width() - dock.icon) / 2, (height() - dock.icon) / 2, Look::pixmap(icon(), dock.icon, dpr));
    p.setOpacity(1);

    if (windows.isEmpty())
        return;
    // The line of a running program has the full length when active or hovered. If the taskbar is upright, it is split lengthwise.
    const qreal in = whole(4 * (1 - line)), length = size - 2 * in, more = qRound((3 + 5 * (1 - line)) * dpr) / dpr;
    const QColor first = Look::over(Look::underline, light);
    if (!several) {
        fill(in, length, 0, 2, first);
    } else if (dock.upright()) {
        fill(in, length, 0, 1, first);
        fill(in, length, 1, 1, Look::underlineGap);
        fill(in, length, 2, 2, Look::underlineMore);
    } else {
        fill(in, length - more - 1, 0, 2, first);
        fill(size - in - more - 1, 1, 0, 2, Look::underlineGap);
        fill(size - in - more, more, 0, 2, Look::underlineMore);
    }
}

int TaskButton::middle() const { return Look::dock.along(mapTo(window(), QPoint(width() / 2, height() / 2))); }

void TaskButton::enterEvent(QEnterEvent *)
{
    m_hover = true;
    refresh();
    Preview::instance()->showFor(windows, screen(), middle());
}

void TaskButton::leaveEvent(QEvent *)
{
    m_hover = m_down = false;
    refresh();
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
    refresh();
}

void TaskButton::mouseReleaseEvent(QMouseEvent *e)
{
    if (!std::exchange(m_down, false))
        return;
    refresh();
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
        b->pinned = w.pinned;
        b->windows = w.windows;
        b->show();
        if (it != old.end())
            old.erase(it);
        else if (m_built && !w.windows.isEmpty())
            b->appear();
        b->refresh();
        m_buttons.append(b);
    }
    m_built = true;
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
