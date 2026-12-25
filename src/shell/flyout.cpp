// SPDX-License-Identifier: GPL-2.0-or-later
#include "flyout.h"
#include "look.h"

#include <QBackingStore>
#include <QDateTime>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScreen>
#include <QTimer>
#include <QWindow>

static QList<Flyout *> &flyouts()
{
    static QList<Flyout *> l;
    return l;
}

Flyout::Flyout(QWidget *content, Corner corner, const QString &scope)
    : m_content(content), m_corner(corner), m_slide(new QPropertyAnimation(content, "pos", this)), m_drop(new QTimer(this))
{
    setAttribute(Qt::WA_TranslucentBackground);
    content->setParent(this);
    using W = LayerShellQt::Window;
    Look::panel(this, scope, W::LayerOverlay, W::Anchors(W::AnchorTop | W::AnchorBottom | W::AnchorLeft | W::AnchorRight), 0,
                W::KeyboardInteractivityOnDemand);
    m_slide->setDuration(160);
    m_slide->setEasingCurve(QEasingCurve::OutCubic);
    m_drop->setSingleShot(true);
    m_drop->setInterval(2000);
    connect(m_drop, &QTimer::timeout, this, &Flyout::dropPictures);
    flyouts().append(this);
    connect(this, &QObject::destroyed, this, [this] { flyouts().removeOne(this); });
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, &Flyout::focusMoved);
}

// The previous popup stays until the next one has the keyboard, so that no window gets it in between.
// While a window of ours has it, such as the taskbar or a menu, that window decides what happens.
void Flyout::focusMoved(QWindow *to)
{
    if (!m_open)
        return;
    if (to && to == windowHandle()) {
        m_hadFocus = true;
        dismissAll(this);
    } else if (!to && m_hadFocus) {
        dismiss();
    }
}

void Flyout::place()
{
    m_content->adjustSize();
    QSize s = m_content->size().boundedTo(size());
    m_content->resize(s);
    const int right = width() - s.width();
    const int x = m_corner == BottomLeft ? 0 : m_corner == BottomRight ? right : qBound(0, m_anchor - s.width() / 2, qMax(0, right));
    const QPoint end(x, height() - s.height());
    if (m_slide->state() == QAbstractAnimation::Running)
        m_slide->setEndValue(end);
    else
        m_content->move(end);
    windowHandle()->setMask(QRect(end, s));
}

void Flyout::open(QScreen *screen)
{
    if (m_open)
        return;
    m_open = true;
    m_hadFocus = false;
    if (screen) {
        setScreen(screen);
        windowHandle()->setScreen(screen);
        setGeometry(QRect(screen->geometry().topLeft(), screen->size() - QSize(0, Look::barHeight)));
    }
    m_slide->stop();
    place();
    const QPoint end = m_content->pos();
    m_slide->setStartValue(end + QPoint(0, 60));
    m_slide->setEndValue(end);
    m_content->move(end + QPoint(0, 60));
    show();
    m_slide->start();
    Q_EMIT openChanged(true);
}

void Flyout::dismiss()
{
    if (!m_open)
        return;
    m_open = false;
    m_closedAt = QDateTime::currentMSecsSinceEpoch();
    m_slide->stop();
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
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(e->rect(), Qt::transparent);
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
