// SPDX-License-Identifier: GPL-2.0-or-later
#include "tasklist.h"
#include "apps.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"
#include "preview.h"
#include "shell.h"
#include "toplevels.h"

#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <functional>

TaskButton::TaskButton(const QString &k, QWidget *parent) : QWidget(parent), key(k) {}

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
        p.fillRect(rect(), m_down ? Look::over(Look::bar, 0x10) : Look::over(Look::bar, 0x20));

    p.drawPixmap((width() - Look::taskIcon) / 2, (Look::barHeight - Look::taskIcon) / 2, Look::pixmap(icon(), Look::taskIcon, devicePixelRatioF()));

    if (windows.isEmpty())
        return;
    // The line under a running program: full width when active or hovered, and split when it has several windows.
    const int full = active || m_hover ? width() : width() - 8, x = (width() - full) / 2, y = Look::barHeight - 2;
    const auto line = [this](const QColor &c) { return m_hover ? Look::over(c, 0x19) : c; };
    if (windows.size() > 1) {
        p.fillRect(x, y, full - 9, 2, line(Look::underline));
        p.fillRect(x + full - 8, y, 8, 2, line(Look::underlineMore));
    } else {
        p.fillRect(x, y, full, 2, line(Look::underline));
    }
}

void TaskButton::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
    Preview::instance()->showFor(windows, screen(), mapTo(window(), QPoint(width() / 2, 0)).x());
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
        Preview::instance()->showFor(windows, screen(), mapTo(window(), QPoint(width() / 2, 0)).x(), true);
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
    Look::popUpAbove(m, this, mapTo(window(), QPoint(width() / 2, 0)).x() - m->sizeHint().width() / 2);
}

// -------------------------------------------------------------------------------------------------

TaskList::TaskList(QWidget *parent) : QWidget(parent)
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

void TaskList::rebuild()
{
    // One button per program: the pinned ones first, then the others in the order they were opened.
    struct Want { QString key; bool pinned; QList<Toplevel *> windows; };
    QList<Want> want;
    for (const QString &id : pinned())
        if (const App *a = Apps::instance()->byId(id))
            want.append({a->id, true, {}});
    for (Toplevel *t : Toplevels::instance()->windows()) {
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

void TaskList::place()
{
    if (m_buttons.isEmpty())
        return;
    // squeeze the buttons when they would not fit
    const int step = qBound(28, width() / int(m_buttons.size()), Look::taskWidth + Look::taskGap);
    int x = 3;
    for (TaskButton *b : std::as_const(m_buttons)) {
        b->setGeometry(x, 0, step - Look::taskGap, Look::barHeight);
        x += step;
    }
}
