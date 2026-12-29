// SPDX-License-Identifier: GPL-2.0-or-later
#include "flyout.h"
#include "desktopicons.h"
#include "entrance.h"
#include "look.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>
#include <utility>

using W = LayerShellQt::Window;

static QList<Flyout *> &flyouts()
{
    static QList<Flyout *> l;
    return l;
}

Flyout::Flyout(QWidget *content, Place place, const QString &scope)
    : m_content(content), m_place(place), m_entrance(new Entrance(content, this))
{
    setAttribute(Qt::WA_TranslucentBackground);
    content->setParent(this);
    Look::panel(this, scope, W::LayerOverlay, W::Anchors(W::AnchorTop | W::AnchorBottom | W::AnchorLeft), 0, W::KeyboardInteractivityOnDemand);
    flyouts().append(this);
    connect(this, &QObject::destroyed, this, [this] { flyouts().removeOne(this); });
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, &Flyout::focusMoved);
}

// The previous popup stays until the next one has the keyboard, so that no window gets it in between.
// While another window of ours has it, such as the taskbar or a menu, that window decides what happens. The desktop is like a program.
void Flyout::focusMoved(QWindow *to)
{
    if (!m_open)
        return;
    if (m_guest) {
        dismiss();
    } else if (to && to == windowHandle()) {
        if (!std::exchange(m_hadFocus, true)) // not when a menu gives it back, which may just have opened the next popup
            dismissAll(this);
    } else if ((!to || DesktopIcons::isDesktop(to)) && m_hadFocus) {
        dismiss();
    }
}

void Flyout::place()
{
    m_content->adjustSize();
    const Look::Dock &bar = Look::dock;
    const QRect room = bar.beside(screen()->geometry());
    const QSize s = m_content->size().boundedTo({room.width(), height()});
    const QMargins shadow = m_content->contentsMargins(); // Its margins take no clicks.
    const QPoint point = m_point - room.topLeft() - QPoint(shadow.left(), shadow.top());
    const bool last = m_place == AtTray || m_place == AtSide; // at the end of the taskbar
    const auto along = [&](int size, int all) { return last ? all - size : qBound(0, m_place == AtStart ? m_anchor : m_anchor - size / 2, qMax(0, all - size)); };

    // Multiples of 20 are whole pixels at every scale in steps of 5 percent. labwc would stretch the picture a little otherwise.
    const int wide = (qMax(s.width(), 160) + 19) / 20 * 20;
    const bool right = m_place != AtPoint && (bar.upright() ? bar.edge == Look::Edge::Right : last);
    const int x = m_place == AtPoint ? point.x() : right ? room.width() - wide : bar.upright() ? 0 : along(wide, room.width());
    auto *panel = W::get(windowHandle());
    panel->setAnchors(W::Anchors(W::AnchorTop | W::AnchorBottom | (right ? W::AnchorRight : W::AnchorLeft)));
    panel->setMargins(bar.room() + QMargins(right ? 0 : x, 0, 0, 0));
    const QRect window(room.x() + x, room.y(), wide, height());
    setGeometry(window);
    windowHandle()->setGeometry(window); // another screen has reset it, but not that of the widget

    const QRect there = m_place == AtPoint ? QRect(QPoint(0, point.y()), s) : QRect(right ? wide - s.width() : bar.upright() ? 0 : along(s.width(), room.width()) - x,
                      bar.upright() ? along(s.height(), height()) : bar.edge == Look::Edge::Top ? 0 : height() - s.height(), s.width(), s.height());
    m_content->setGeometry(there);
    m_entrance->setGeometry(there);
    windowHandle()->setMask(there.marginsRemoved(shadow));
}

void Flyout::open(QScreen *screen, bool atOnce)
{
    if (m_open)
        return;
    m_open = true;
    m_hadFocus = false;
    W::get(windowHandle())->setKeyboardInteractivity(m_guest ? W::KeyboardInteractivityNone : W::KeyboardInteractivityOnDemand);
    if (m_guest)
        qApp->installEventFilter(this);
    if (screen) {
        setScreen(screen);
        windowHandle()->setScreen(screen);
    }
    resize(width(), Look::dock.beside(this->screen()->geometry()).height()); // labwc says later whether there is so much room
    place();
    if (!atOnce && m_place != AtPoint)
        m_entrance->begin(m_place == AtSide);
    show();
    Q_EMIT openChanged(true);
}

void Flyout::dismiss()
{
    if (!m_open)
        return;
    m_open = false;
    qApp->removeEventFilter(this);
    m_closed.start();
    m_entrance->end();
    hide();
    Look::dropPictures(this);
    Q_EMIT openChanged(false);
}

void Flyout::toggle(QScreen *screen)
{
    if (m_open)
        dismiss();
    else if (!m_closed.isValid() || m_closed.hasExpired(150)) // the same click may have closed it already
        open(screen);
}

void Flyout::dismissAll(const Flyout *except)
{
    for (Flyout *f : std::as_const(flyouts()))
        if (f != except)
            f->dismiss();
}

void Flyout::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    Look::clear(p, e->rect());
}

void Flyout::resizeEvent(QResizeEvent *) { place(); }

void Flyout::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        dismiss();
    else
        QWidget::keyPressEvent(e);
}

// What happens in the other windows of the shell while this one is a guest
bool Flyout::eventFilter(QObject *o, QEvent *e)
{
    const auto *w = qobject_cast<const QWidget *>(o);
    if (!w || w->window() == this)
        return false;
    if (e->type() == QEvent::MouseButtonPress) {
        dismiss();
    } else if (e->type() == QEvent::KeyPress) {
        const auto *k = static_cast<const QKeyEvent *>(e);
        QKeyEvent copy(k->type(), k->key(), k->modifiers(), k->text(), k->isAutoRepeat());
        QCoreApplication::sendEvent(m_content, &copy);
        if (copy.isAccepted())
            return true;
        if (!k->text().isEmpty()) // The user goes on typing there.
            dismiss();
    }
    return false;
}

bool Flyout::event(QEvent *e)
{
    if (e->type() == QEvent::LayoutRequest)
        place();
    return QWidget::event(e);
}
