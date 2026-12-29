// SPDX-License-Identifier: GPL-2.0-or-later
#include "view.h"
#include "common/ui.h"

#include <QCoreApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPointer>
#include <QThreadPool>
#include <cmath>

static QSize sizeAt(const QSize &picture, double zoom) { return QSize(qRound(picture.width() * zoom), qRound(picture.height() * zoom)).expandedTo({1, 1}); }

double View::fitting(const QSize &picture, const QSize &room)
{
    if (picture.isEmpty() || room.isEmpty())
        return 1;
    return std::min({1.0, double(room.width()) / picture.width(), double(room.height()) / picture.height()});
}

QImage View::copyFor(const QImage &picture, const QSize &room)
{
    const double zoom = fitting(picture.size(), room);
    return zoom < 1 ? picture.scaled(sizeAt(picture.size(), zoom), Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : QImage();
}

View::View(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setProperty("noRing", true);
    m_way.setDuration(130);
    m_way.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_way, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) { put(std::exp(v.toDouble()), m_around); });
    connect(&m_way, &QVariantAnimation::finished, this, [this] { put(m_goal, m_around); });
}

double View::most() const
{
    const double fill = m_picture.isNull() ? 1 : std::min(double(room().width()) / m_picture.width(), double(room().height()) / m_picture.height());
    return qMax(8.0, fill);
}

QRect View::pixels() const
{
    const double d = devicePixelRatioF();
    return {QPoint(qRound(m_room.x() * d), qRound(m_room.y() * d)), QPoint(qRound((m_room.x() + m_room.width()) * d) - 1, qRound((m_room.y() + m_room.height()) * d) - 1)};
}

QRect View::place() const
{
    const QRect room = pixels();
    const QSize size = sizeAt(m_picture.size(), m_zoom);
    const auto along = [this](int from, int have, int need, double center) {
        return need <= have ? from + (have - need) / 2 : qBound(from + have - need, qRound(from + have / 2.0 - center * m_zoom), from);
    };
    return {QPoint(along(room.x(), room.width(), size.width(), m_center.x()), along(room.y(), room.height(), size.height(), m_center.y())), size};
}

bool View::canMove() const { return place().width() > room().width() || place().height() > room().height(); }

void View::setPicture(const QImage &picture, const QImage &copy)
{
    m_way.stop();
    m_text.clear();
    m_picture = picture;
    m_copy = copy;
    m_moving = m_held = false;
    m_fitted = true;
    settle();
}

void View::change(const QImage &picture)
{
    const bool same = picture.size() == m_picture.size();
    m_picture = picture;
    m_copy = {};
    m_moving = true;
    same ? update() : settle();
}

void View::setText(const QString &text)
{
    m_way.stop();
    m_picture = m_copy = {};
    m_text = text;
    m_fitted = true;
    settle();
}

void View::revise(const QImage &picture, const std::function<void(QPainter &)> &same)
{
    m_way.stop();
    if (same && picture.size() == m_picture.size() && m_copy.size() == place().size()) {
        QPainter p(&m_copy);
        p.scale(double(m_copy.width()) / picture.width(), double(m_copy.height()) / picture.height());
        same(p);
    } else {
        m_copy = {};
    }
    m_picture = picture;
    // A picture of a usual size is prepared at once, so that it does not look coarse for a moment.
    if (m_fitted && m_copy.isNull() && qint64(picture.width()) * picture.height() < 9'000'000)
        m_copy = copyFor(picture, room());
    settle();
}

void View::setTool(Tool *tool)
{
    m_tool = tool;
    m_drawing = false;
    point();
    update();
}

QPointF View::toPicture(const QPointF &at) const { return (at * devicePixelRatioF() - place().topLeft()) / m_zoom; }
QPointF View::toWindow(const QPointF &point) const { return (point * m_zoom + place().topLeft()) / devicePixelRatioF(); }

void View::setRoom(const QRect &all, const QColor &ground, int margin)
{
    const QRect room = all.adjusted(margin, margin, -margin, -margin);
    if (m_all == all && m_room == room && m_ground == ground)
        return;
    m_all = all;
    m_room = room;
    m_ground = ground;
    m_way.stop();
    settle();
}

// After the picture or the room has changed
void View::settle()
{
    if (m_fitted || m_zoom < least()) {
        m_fitted = true;
        m_zoom = least();
    }
    m_goal = m_zoom;
    put(m_zoom, middle());
}

void View::go(double zoom, const QPointF &around, bool smoothly)
{
    if (m_picture.isNull())
        return;
    m_goal = qBound(least(), zoom, most());
    m_around = around;
    m_way.stop();
    if (!smoothly || qAbs(std::log(m_goal / m_zoom)) < 0.02)
        return put(m_goal, around);
    m_way.setStartValue(std::log(m_zoom));
    m_way.setEndValue(std::log(m_goal));
    m_way.start();
}

// What is at this point of the window stays there.
void View::put(double zoom, const QPointF &around)
{
    const double d = devicePixelRatioF();
    const QRect room = pixels();
    const QPointF mid = QRectF(room).center(), at = around * d;
    if (!qFuzzyCompare(zoom, m_zoom)) {
        const QPointF point = (at - place().topLeft()) / m_zoom;
        m_zoom = zoom;
        m_center = point + (mid - at) / zoom;
    }
    m_fitted = m_zoom <= least() * 1.0001;
    if (m_fitted)
        m_zoom = least();
    m_center = (mid - place().topLeft()) / m_zoom; // not further than the edges of the picture allow
    if (m_way.state() != QAbstractAnimation::Running)
        sharpen();
    point();
    update();
    Q_EMIT zoomed();
}

void View::setZoom(double zoom) { go(zoom, middle(), false); }
void View::toggle(const QPointF &around) { go(m_fitted ? 1 : least(), around); }

void View::step(double notches, const QPointF &around, bool smoothly)
{
    const double from = smoothly && m_way.state() == QAbstractAnimation::Running ? m_goal : m_zoom;
    double to = from * std::pow(1.25, notches);
    if ((from < 0.999 && to > 1) || (from > 1.001 && to < 1))
        to = 1;
    go(to, around, smoothly);
}

// The quick way to draw a picture smaller loses fine lines. So a better copy is made as soon as the size stays.
void View::sharpen()
{
    const QSize size = place().size(), room = this->room();
    if (m_moving || m_picture.isNull() || m_zoom >= 1 || m_copy.size() == size || m_busy || qint64(size.width()) * size.height() > 3LL * room.width() * room.height())
        return;
    m_busy = true; // one at a time
    QThreadPool::globalInstance()->start([me = QPointer(this), picture = m_picture, size] {
        const QImage copy = picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QMetaObject::invokeMethod(qApp, [me, copy, key = picture.cacheKey()] {
            if (!me)
                return;
            me->m_busy = false;
            if (me->m_picture.cacheKey() == key) {
                me->m_copy = copy;
                me->update();
            }
            if (me->m_way.state() != QAbstractAnimation::Running)
                me->sharpen();
        });
    }, 2);
}

void View::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.fillRect(e->rect(), m_ground);
    if (m_picture.isNull()) {
        int wide = 0; // of the longest line, if it fits
        for (const QString &line : m_text.split(u'\n'))
            wide = qBound(wide, Ui::widthOf(Ui::font(Ui::body), line) + 1, qMin(520, m_room.width() - 48));
        const int high = Ui::paragraph(nullptr, Ui::body, {0, 0, wide, 9999}, m_text);
        p.setPen(m_ground.lightness() < 128 ? QColor(Qt::white) : Ui::ink(100));
        Ui::paragraph(&p, Ui::body, {m_room.x() + (m_room.width() - wide) / 2, m_room.y() + (m_room.height() - high) / 2, wide, high}, m_text);
        return;
    }
    const double d = devicePixelRatioF();
    p.setClipRect(m_all);
    p.save();
    p.scale(1 / d, 1 / d);
    paintPicture(p);
    p.restore();
    if (m_tool)
        m_tool->paint(p);
}

void View::paintPicture(QPainter &p)
{
    const QRect r = place();
    if (m_copy.size() == r.size())
        return p.drawImage(r.topLeft(), m_copy);
    if (m_picture.size() == r.size())
        return p.drawImage(r.topLeft(), m_picture);
    // Only what can be seen, and with whole pixels of the picture around it
    const double d = devicePixelRatioF();
    const QImage &from = m_copy.width() > r.width() && m_copy.height() > r.height() ? m_copy : m_picture;
    const double x = double(r.width()) / from.width(), y = double(r.height()) / from.height();
    const QRect seen = QRectF(m_all.x() * d, m_all.y() * d, m_all.width() * d, m_all.height() * d).toAlignedRect() & r;
    const QRect part = QRectF((seen.x() - r.x()) / x, (seen.y() - r.y()) / y, seen.width() / x, seen.height() / y).toAlignedRect().adjusted(-2, -2, 2, 2) & from.rect();
    p.setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 3); // Above that, one looks at the pixels.
    p.drawImage(QRectF(r.x() + part.x() * x, r.y() + part.y() * y, part.width() * x, part.height() * y), from, part);
}

// --- the mouse ---

void View::point()
{
    if (m_tool && !m_hidden && !m_held && !m_hand)
        return setCursor(m_tool->cursor(mapFromGlobal(QCursor::pos())));
    const Qt::CursorShape shape = m_hidden ? Qt::BlankCursor : m_held ? Qt::ClosedHandCursor : canMove() ? Qt::OpenHandCursor : Qt::ArrowCursor;
    if (cursor().shape() != shape)
        setCursor(shape);
}

void View::hidePointer()
{
    m_hidden = !m_held;
    point();
}

void View::mousePressEvent(QMouseEvent *e)
{
    if (m_tool && !m_hand && !m_held && e->button() == Qt::LeftButton && !m_picture.isNull()) {
        m_drawing = true;
        return m_tool->press(e->position(), e->modifiers());
    }
    if ((e->button() != Qt::LeftButton && e->button() != Qt::MiddleButton) || !canMove() || m_drawing)
        return e->ignore();
    m_held = true;
    m_grab = e->position();
    point();
}

void View::mouseMoveEvent(QMouseEvent *e)
{
    m_hidden = false;
    point();
    Q_EMIT pointed();
    if (m_drawing)
        m_tool->move(e->position(), e->modifiers());
    if (!m_held)
        return;
    m_way.stop();
    m_center -= (e->position() - m_grab) * devicePixelRatioF() / m_zoom;
    m_grab = e->position();
    m_center = (QRectF(pixels()).center() - place().topLeft()) / m_zoom;
    update();
}

void View::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton && e->button() != Qt::MiddleButton)
        return e->ignore();
    if (std::exchange(m_drawing, false))
        m_tool->release();
    m_held = false;
    point();
}

void View::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (m_tool && !m_hand)
        mousePressEvent(e); // two short lines
    else if (e->button() == Qt::LeftButton)
        toggle(e->position());
}

// While the space bar is held down, the picture can be moved although there is a tool.
void View::setHand(bool on)
{
    m_hand = on;
    point();
}
void View::keyPressEvent(QKeyEvent *e)
{
    if (e->key() != Qt::Key_Space || !m_tool)
        return e->ignore();
    if (!e->isAutoRepeat() && !m_drawing)
        setHand(true);
}
void View::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() != Qt::Key_Space || !m_hand)
        return e->ignore();
    if (!e->isAutoRepeat())
        setHand(false);
}

void View::wheelEvent(QWheelEvent *e)
{
    const bool fingers = e->phase() != Qt::NoScrollPhase && !e->pixelDelta().isNull();
    step(fingers ? e->pixelDelta().y() / 60.0 : e->angleDelta().y() / 120.0, e->position(), !fingers);
}

bool View::event(QEvent *e)
{
    if (e->type() == QEvent::NativeGesture)
        if (const auto *g = static_cast<QNativeGestureEvent *>(e); g->gestureType() == Qt::ZoomNativeGesture) {
            go(m_zoom * (1 + g->value()), g->position(), false);
            return true;
        }
    if (e->type() == QEvent::DevicePixelRatioChange)
        settle();
    return QWidget::event(e);
}
