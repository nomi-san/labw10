// SPDX-License-Identifier: GPL-2.0-or-later
#include "entrance.h"
#include "common/effects.h"
#include "common/frames.h"
#include "look.h"

#include <QBackingStore>
#include <QEasingCurve>
#include <QMouseEvent>
#include <QPainter>
#include <utility>

// Measured on Windows 10, in ms and in pixels at 100%. The popup moves in whole pixels, but its parts do not. The Action Center comes in
// from the side with its whole width, and does not fade.
static constexpr int moving = 500, movingSide = 550, fading = 110, later = 33; // the parts begin later
static constexpr double way = 82, partWay = 58, partMore = 0.2045; // for each pixel between the far edge of the popup and the part

static QEasingCurve curve(const QPointF &a, const QPointF &b)
{
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment(a, b, {1, 1});
    return c;
}

// How much of the way is still ahead, from 1 to 0, after this part of the time
static double ahead(double part)
{
    static const QEasingCurve c = curve({.1, .9}, {.2, 1});
    return 1 - c.valueForProgress(qBound(0.0, part, 1.0));
}

Entrance::Entrance(QWidget *popup, QWidget *window) : QWidget(window), m_popup(popup)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_OpaquePaintEvent); // so that Qt does not draw the popup below it
    setAttribute(Qt::WA_NoSystemBackground);
    hide();
    m_run.setStartValue(0);
    connect(&m_run, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_run, &QVariantAnimation::finished, this, &Entrance::end);
}

void Entrance::begin(bool fromSide)
{
    end();
    if (!Effects::on(Effects::Popups))
        return;
    m_side = fromSide;
    switch (Look::dock.edge) {
    case Look::Edge::Bottom: m_from = {0, 1}; break;
    case Look::Edge::Left: m_from = {-1, 0}; break;
    case Look::Edge::Top: m_from = {0, -1}; break;
    case Look::Edge::Right: m_from = {1, 0}; break;
    }
    if (m_side && !Look::dock.upright())
        m_from = {1, 0};
    const int time = m_side ? movingSide : moving + later;
    m_run.setEndValue(time);
    m_run.setDuration(time);
    m_first = true;
    m_run.setCurrentTime(0);
    m_mouse = m_drawnMouse = {-1, -1};
    m_heard = window()->windowHandle();
    m_heard->installEventFilter(this);
    raise();
    show();
}

void Entrance::end()
{
    if (m_heard)
        m_heard->removeEventFilter(this);
    m_heard = nullptr;
    m_run.stop();
    hide();
    m_picture = m_moved = {};
}

// Takes the picture of the popup.
void Entrance::take()
{
    int whole = 1; // so many units are a whole number of pixels
    while (whole < 120 && qAbs(whole * m_dpr - qRound(whole * m_dpr)) > 0.001)
        ++whole;
    m_area = geometry();
    m_start = {m_area.x() / whole * whole, m_area.y() / whole * whole};
    const QPointF end = QPointF(m_area.right() + 1 - m_start.x(), m_area.bottom() + 1 - m_start.y()) * m_dpr;
    m_picture = QImage(qCeil(end.x() - 0.001), qCeil(end.y() - 0.001), QImage::Format_ARGB32_Premultiplied);
    m_picture.fill(Qt::transparent);
    m_picture.setDevicePixelRatio(m_dpr);
    m_popup->render(&m_picture, m_area.topLeft() - m_start, {}, QWidget::DrawChildren);
    m_picture.setDevicePixelRatio(1);
    m_drawnMouse = m_mouse;
    const auto *popup = dynamic_cast<const InParts *>(m_popup);
    m_parts = popup ? popup->parts() : InParts::Parts();
    m_moved = m_parts.list.isEmpty() ? QImage() : m_picture.copy();
}

// The mouse has moved. What is below it now, and what was before, may look different: a part, or else everything beside them.
void Entrance::followMouse()
{
    const QPoint corner = m_area.topLeft() - m_start;
    bool beside = false;
    QRect done;
    m_picture.setDevicePixelRatio(m_dpr);
    for (const QPoint &mouse : {std::exchange(m_drawnMouse, m_mouse), m_mouse}) {
        if (!rect().contains(mouse) || done.contains(mouse))
            continue;
        const auto part = std::find_if(m_parts.list.cbegin(), m_parts.list.cend(), [&](const InParts::Part &p) { return p.place.contains(mouse); });
        if (part == m_parts.list.cend()) {
            beside = true;
            continue;
        }
        done = part->place;
        QPainter(&m_picture).fillRect(done.translated(corner), m_parts.ground);
        part->of->render(&m_picture, corner + done.topLeft(), done.translated(-part->of->mapTo(m_popup, QPoint())), QWidget::DrawChildren);
    }
    const QRegion rest = QRegion(rect()) - m_parts.field;
    if (beside)
        m_popup->render(&m_picture, corner + rest.boundingRect().topLeft(), rest, QWidget::DrawChildren);
    m_picture.setDevicePixelRatio(1);
    if (beside && !m_moved.isNull()) {
        QPainter p(&m_moved);
        for (const QRect &r : rest)
            p.drawImage(pixels(r).topLeft(), m_picture, pixels(r));
    }
}

// Where a part of the popup is in the pictures
QRect Entrance::pixels(const QRect &r) const
{
    const QRect in = r.translated(m_area.topLeft() - m_start);
    const QPoint a(qRound(in.x() * m_dpr), qRound(in.y() * m_dpr)), b(qRound((in.right() + 1) * m_dpr), qRound((in.bottom() + 1) * m_dpr));
    return {a, b - QPoint(1, 1)};
}

void Entrance::arrange(double time)
{
    const double left = ahead((time - later) / moving) * m_dpr;
    const bool upright = m_from.y();
    const QPoint one = upright ? QPoint(0, 1) : QPoint(1, 0);
    QPainter p(&m_moved);
    const QRect field = pixels(m_parts.field);
    p.fillRect(field, m_parts.ground);
    p.setClipRect(field);
    for (const InParts::Part &part : std::as_const(m_parts.list)) {
        const double middle = upright ? part.place.y() + part.place.height() / 2.0 : part.place.x() + part.place.width() / 2.0;
        const double from = m_from.x() + m_from.y() > 0 ? middle : (upright ? height() : width()) - middle;
        const double at = (partWay + partMore * from) * left * (m_from.x() + m_from.y());
        const int pixel = qFloor(at);
        QRect r = pixels(part.place);
        // Between two pixels it is at both, and stronger at the nearer one.
        p.setOpacity(1);
        p.drawImage(r.topLeft() + one * pixel, m_picture, r);
        r.setTopLeft(r.topLeft() - one);
        p.setOpacity(at - pixel);
        p.drawImage(r.topLeft() + one * (pixel + 1), m_picture, r);
    }
}

void Entrance::paintEvent(QPaintEvent *)
{
    if (std::exchange(m_dpr, devicePixelRatioF()) != devicePixelRatioF() || m_picture.isNull() || m_area != geometry())
        take();
    else if (m_mouse != m_drawnMouse)
        followMouse();
    const double time = m_run.currentTime();
    if (!m_parts.list.isEmpty())
        arrange(time);

    static const QEasingCurve fade = curve({0, 0}, {.58, 1});
    QPainter p(this);
    Look::clear(p, rect());
    p.scale(1 / m_dpr, 1 / m_dpr);
    p.setOpacity(m_side ? 1 : fade.valueForProgress(qMin(1.0, time / fading)));
    const double far = m_side ? width() * ahead(time / movingSide) : way * ahead(time / moving);
    p.drawImage(QPointF(m_start - pos()) * m_dpr + m_from * qRound(far * m_dpr), m_parts.list.isEmpty() ? m_picture : m_moved);
    if (std::exchange(m_first, false)) { // The first picture takes longest. The time runs from when it is there.
        m_run.start();
        Frames::after(window()->windowHandle());
        QMetaObject::invokeMethod(this, &Entrance::prepare, Qt::QueuedConnection);
    }
}

// Qt has two pictures of the window, and makes the second one only when it needs it. That takes a while, so it is better done now, while
// the first one is on its way to the screen, than during the motion.
void Entrance::prepare()
{
    if (QBackingStore *pictures = window()->backingStore(); pictures && isVisible()) {
        pictures->beginPaint(QRect(0, 0, 1, 1));
        pictures->endPaint();
    }
}

bool Entrance::eventFilter(QObject *, QEvent *e)
{
    switch (e->type()) {
    case QEvent::MouseMove:
        m_mouse = static_cast<QMouseEvent *>(e)->position().toPoint() - pos();
        break;
    case QEvent::Leave:
        m_mouse = {-1, -1};
        break;
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
    case QEvent::KeyPress:
    case QEvent::TouchBegin:
        end();
        break;
    default:
        break;
    }
    return false;
}
