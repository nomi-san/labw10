// SPDX-License-Identifier: GPL-2.0-or-later
#include "flyout.h"
#include "desktopicons.h"
#include "look.h"

#include <QBackingStore>
#include <QDateTime>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <utility>

static QList<Flyout *> &flyouts()
{
    static QList<Flyout *> l;
    return l;
}

Flyout::Flyout(QWidget *content, Place place, const QString &scope)
    : m_content(content), m_place(place), m_drop(new QTimer(this))
{
    setAttribute(Qt::WA_TranslucentBackground);
    content->setParent(this);
    using W = LayerShellQt::Window;
    Look::panel(this, scope, W::LayerOverlay, W::Anchors(W::AnchorTop | W::AnchorBottom | W::AnchorLeft | W::AnchorRight), 0,
                W::KeyboardInteractivityOnDemand);
    m_slide.setStartValue(1.0);
    m_slide.setEndValue(0.0);
    m_slide.setDuration(160);
    m_slide.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_slide, &QVariantAnimation::valueChanged, this, &Flyout::put);
    m_drop->setSingleShot(true);
    m_drop->setInterval(2000);
    connect(m_drop, &QTimer::timeout, this, &Flyout::dropPictures);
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
    if (to && to == windowHandle()) {
        if (!std::exchange(m_hadFocus, true)) // not when a menu gives it back, which may just have opened the next popup
            dismissAll(this);
    } else if ((!to || DesktopIcons::isDesktop(to)) && m_hadFocus) {
        dismiss();
    }
}

void Flyout::place()
{
    m_content->adjustSize();
    QSize s = m_content->size().boundedTo(size());
    m_content->resize(s);
    const Look::Dock &bar = Look::dock;
    const int right = width() - s.width(), bottom = height() - s.height();
    const auto along = [this](int size, int last) { return m_place == AtTray ? last : qBound(0, m_place == AtStart ? m_anchor : m_anchor - size / 2, qMax(0, last)); };
    m_there = bar.upright() ? QPoint(bar.edge == Look::Edge::Left ? 0 : right, along(s.height(), bottom))
                            : QPoint(along(s.width(), right), bar.edge == Look::Edge::Top ? 0 : bottom);
    put();
    windowHandle()->setMask(QRect(m_there, s));
}

void Flyout::put() { m_content->move(m_there + m_way * m_slide.currentValue().toDouble()); }

void Flyout::open(QScreen *screen)
{
    if (m_open)
        return;
    m_open = true;
    m_hadFocus = false;
    if (screen) {
        setScreen(screen);
        windowHandle()->setScreen(screen);
        setGeometry(Look::dock.beside(screen->geometry()));
        LayerShellQt::Window::get(windowHandle())->setMargins(Look::dock.room());
    }
    const Look::Edge edge = Look::dock.edge; // it comes out of the taskbar
    m_way = edge == Look::Edge::Left ? QPoint(-60, 0) : edge == Look::Edge::Top ? QPoint(0, -60) : edge == Look::Edge::Right ? QPoint(60, 0) : QPoint(0, 60);
    m_slide.setCurrentTime(0);
    place();
    m_first = true;
    show();
    Q_EMIT openChanged(true);
}

void Flyout::dismiss()
{
    if (!m_open)
        return;
    m_open = false;
    m_closedAt = QDateTime::currentMSecsSinceEpoch();
    m_slide.stop();
    hide();
    m_drop->start();
    Q_EMIT openChanged(false);
}

// Qt keeps two pictures of the window. They are as large as the screen, so give them back while the popup is closed.
void Flyout::dropPictures()
{
    QBackingStore *pictures = backingStore();
    if (m_open || !pictures)
        return;
    pictures->resize({1, 1});
    pictures->beginPaint(QRect(0, 0, 1, 1)); // this is when Qt lets go of the old ones
    pictures->endPaint();
}

void Flyout::toggle(QScreen *screen)
{
    if (m_open)
        dismiss();
    else if (QDateTime::currentMSecsSinceEpoch() - m_closedAt > 150) // the same click may have closed it already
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
    if (std::exchange(m_first, false)) // The first picture takes longest. The time runs from when it can be seen.
        m_slide.start();
}

void Flyout::resizeEvent(QResizeEvent *) { place(); }

void Flyout::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        dismiss();
    else
        QWidget::keyPressEvent(e);
}

bool Flyout::event(QEvent *e)
{
    if (e->type() == QEvent::LayoutRequest)
        place();
    return QWidget::event(e);
}
