// SPDX-License-Identifier: GPL-2.0-or-later
#include "tools.h"
#include "common/ui.h"
#include "sheet.h"

#include <QPainter>
#include <QPixmap>

// --- drawing ---

void Drawer::press(const QPointF &at, Qt::KeyboardModifiers)
{
    if (what == Eraser)
        return erase(at);
    const Tip &t = tips[what];
    m_free = {m_view->toPicture(at)};
    m_now = {what == Pen ? Stroke::Pen : Stroke::Highlighter, t.color, t.size * unit, t.ends, m_free};
    m_view->update();
}

void Drawer::move(const QPointF &at, Qt::KeyboardModifiers keys)
{
    if (what == Eraser)
        return erase(at);
    if (m_free.isEmpty())
        return;
    const QPointF point = m_view->toPicture(at);
    if (QPointF way = point - m_free.last(); QPointF::dotProduct(way, way) * m_view->scale() * m_view->scale() >= 1)
        m_free << point;
    m_now.points = keys & Qt::ShiftModifier ? QList<QPointF>{m_free.first(), point} : m_free;
    m_view->update();
}

void Drawer::release()
{
    m_free.clear();
    if (!m_now.points.isEmpty())
        Q_EMIT drawn(std::exchange(m_now, {}));
}

void Drawer::erase(const QPointF &at)
{
    const QPointF point = m_view->toPicture(at);
    for (qsizetype i = sheet->strokes().size() - 1; i >= 0; --i)
        if (sheet->strokes()[i].isAt(point, 4 / m_view->scale()))
            Q_EMIT erased(i);
}

void Drawer::paint(QPainter &p)
{
    if (m_now.points.isEmpty())
        return;
    p.save();
    p.translate(m_view->toWindow({}));
    p.scale(m_view->scale(), m_view->scale());
    m_now.draw(p);
    p.restore();
}

// As large as the line will be
QCursor Drawer::cursor(const QPointF &) const
{
    const double d = m_view->devicePixelRatioF(), size = what == Eraser ? 14 : qBound(5.0, tips[what].size * unit * m_view->scale(), 100.0), wide = what == Highlighter ? qMax(4.0, size / 4) : size;
    const int side = int(size) + 6;
    QPixmap pm(QSize(side, side) * d);
    pm.setDevicePixelRatio(d);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r((side - wide) / 2, (side - size) / 2, wide, size);
    const QColor c = what == Eraser ? QColor(Qt::white) : tips[what].color;
    p.setBrush(what == Highlighter ? QColor(c.red(), c.green(), c.blue(), 160) : c);
    // A dark and a bright line can be seen on every ground.
    const auto shape = [&](const QRectF &on) { what == Highlighter ? p.drawRect(on) : p.drawEllipse(on); };
    p.setPen(QPen(QColor(255, 255, 255, 200), 2.5));
    shape(r);
    p.setPen(QPen(QColor(0, 0, 0, 200), 1));
    shape(r);
    p.end();
    return QCursor(pm, side / 2, side / 2);
}

// --- cropping ---

static constexpr double least = 16; // of the part, in pixels of the window

void Cropper::begin(const QSize &picture)
{
    m_all = picture;
    m_part = QRectF({}, m_all);
    m_ratio = 0;
    m_held = false;
}

void Cropper::turn(int turns)
{
    for (int i = 0; i < (turns & 3); ++i) {
        m_part = QRectF(m_all.height() - m_part.bottom(), m_part.left(), m_part.height(), m_part.width());
        m_all.transpose();
        if (m_ratio > 0)
            m_ratio = 1 / m_ratio;
    }
}

// The largest part with this shape around the same middle
void Cropper::setRatio(double ratio)
{
    m_ratio = ratio;
    if (ratio <= 0)
        return m_view->update();
    const QSizeF size = QSizeF(ratio, 1).scaled(m_all, Qt::KeepAspectRatio);
    const QPointF middle = m_part.center();
    m_part = QRectF(QPointF(qBound(0.0, middle.x() - size.width() / 2, m_all.width() - size.width()), qBound(0.0, middle.y() - size.height() / 2, m_all.height() - size.height())), size);
    m_view->update();
}

QRect Cropper::part() const
{
    const QPoint from(qRound(m_part.left()), qRound(m_part.top()));
    return QRect(from, QSize(qRound(m_part.width()), qRound(m_part.height())).expandedTo({1, 1})) & QRect({}, m_all.toSize());
}

QPointF Cropper::handle(const Side &s) const { return m_part.center() + QPointF(s.x * m_part.width() / 2, s.y * m_part.height() / 2); }

bool Cropper::find(const QPointF &at, Side *side) const
{
    double best = 16;
    bool found = false;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y) {
            const QPointF way = m_view->toWindow(handle({x, y})) - at;
            // Between the handles, the whole edge can be taken.
            const QRectF r(m_view->toWindow(m_part.topLeft()), m_view->toWindow(m_part.bottomRight()));
            const bool edge = (x == 0) != (y == 0) && (x ? at.y() > r.top() && at.y() < r.bottom() : at.x() > r.left() && at.x() < r.right());
            const double distance = edge ? (x ? qAbs(way.x()) : qAbs(way.y())) + 6 : qMax(qAbs(way.x()), qAbs(way.y()));
            if ((x || y) && distance < best) {
                best = distance;
                *side = {x, y};
                found = true;
            }
        }
    if (!found && m_part.contains(m_view->toPicture(at))) {
        *side = {0, 0};
        found = true;
    }
    return found;
}

void Cropper::press(const QPointF &at, Qt::KeyboardModifiers)
{
    m_held = find(at, &m_side);
    if (m_held)
        m_grab = handle(m_side) - m_view->toPicture(at);
    m_view->update();
}

void Cropper::move(const QPointF &at, Qt::KeyboardModifiers)
{
    if (!m_held)
        return;
    const QPointF to = m_view->toPicture(at) + m_grab;
    const auto [x, y] = m_side;
    if (!x && !y) {
        m_part.moveCenter(to);
        m_part.moveTo(qBound(0.0, m_part.left(), m_all.width() - m_part.width()), qBound(0.0, m_part.top(), m_all.height() - m_part.height()));
        return m_view->update();
    }
    const double small = qMin(least / m_view->scale(), qMin(m_all.width(), m_all.height()));
    if (m_ratio <= 0) {
        if (x < 0) m_part.setLeft(qBound(0.0, to.x(), qMax(0.0, m_part.right() - small)));
        if (x > 0) m_part.setRight(qBound(qMin(m_all.width(), m_part.left() + small), to.x(), m_all.width()));
        if (y < 0) m_part.setTop(qBound(0.0, to.y(), qMax(0.0, m_part.bottom() - small)));
        if (y > 0) m_part.setBottom(qBound(qMin(m_all.height(), m_part.top() + small), to.y(), m_all.height()));
        return m_view->update();
    }
    // The opposite corner stays, or the opposite edge with its middle.
    const QPointF fixed = handle({-x, -y});
    const auto space = [](int side, double at, double all) { return side > 0 ? all - at : side < 0 ? at : 2 * qMin(at, all - at); };
    const double wide = space(x, fixed.x(), m_all.width()), high = space(y, fixed.y(), m_all.height());
    double w = qMax(x ? (to.x() - fixed.x()) * x : 0, y ? (to.y() - fixed.y()) * y * m_ratio : 0);
    w = qMin(qMax(w, small * qMax(1.0, m_ratio)), qMin(wide, high * m_ratio));
    const double h = w / m_ratio;
    m_part = QRectF(x > 0 ? fixed.x() : x < 0 ? fixed.x() - w : fixed.x() - w / 2, y > 0 ? fixed.y() : y < 0 ? fixed.y() - h : fixed.y() - h / 2, w, h);
    m_view->update();
}

void Cropper::release()
{
    m_held = false;
    m_view->update();
}

void Cropper::paint(QPainter &p)
{
    const QRect r = part();
    const QRectF all(m_view->toWindow({}), m_view->toWindow({m_all.width(), m_all.height()})), in(m_view->toWindow(r.topLeft()), m_view->toWindow(QPointF(r.topLeft()) + QPointF(r.width(), r.height())));
    const QColor dark(0, 0, 0, 140);
    p.fillRect(QRectF(all.left(), all.top(), all.width(), in.top() - all.top()), dark);
    p.fillRect(QRectF(all.left(), in.bottom(), all.width(), all.bottom() - in.bottom()), dark);
    p.fillRect(QRectF(all.left(), in.top(), in.left() - all.left(), in.height()), dark);
    p.fillRect(QRectF(in.right(), in.top(), all.right() - in.right(), in.height()), dark);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 1));
    p.drawRect(in);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(0, 0, 0, 60), 1));
    p.setBrush(Qt::white);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            if (x || y)
                p.drawEllipse(in.center() + QPointF(x * in.width() / 2, y * in.height() / 2), 7, 7);
    p.restore();
    if (!m_held)
        return;
    const QString size = QStringLiteral("%1 × %2").arg(r.width()).arg(r.height());
    const QFont f = Ui::font(Ui::small);
    const int wide = Ui::widthOf(f, size) + 24;
    const QRectF box(qRound(in.center().x() - wide / 2.0), qRound(qMax(in.top() + 8, in.bottom() - 34)), wide, 22);
    p.fillRect(box, QColor(30, 30, 30));
    p.setPen(Qt::white);
    p.setFont(f);
    Ui::line(p, box.topLeft() + QPointF(12, 3), size);
}

QCursor Cropper::cursor(const QPointF &at) const
{
    Side s{0, 0};
    if (m_held)
        s = m_side;
    else if (!find(at, &s))
        return Qt::ArrowCursor;
    return !s.x && !s.y ? Qt::SizeAllCursor : !s.x ? Qt::SizeVerCursor : !s.y ? Qt::SizeHorCursor : s.x == s.y ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
}
