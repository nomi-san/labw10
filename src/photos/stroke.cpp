// SPDX-License-Identifier: GPL-2.0-or-later
#include "stroke.h"

#include <QLineF>
#include <QPainter>
#include <QTransform>
#include <cmath>

// Two short lines at the first of these points, which look away from the others
static void addArrow(QPainterPath &path, const QList<QPointF> &points, double width)
{
    double length = 0;
    for (qsizetype i = 1; i < points.size(); ++i)
        length += QLineF(points[i - 1], points[i]).length();
    if (length < 1)
        return;
    // The direction over a short way, because a hand trembles
    QPointF from = points.last();
    for (const QPointF &p : points)
        if (QLineF(points.first(), p).length() > 3 * width) {
            from = p;
            break;
        }
    QLineF side(points.first(), from);
    side.setLength(qMin(4.5 * width, length));
    const double angle = side.angle();
    for (const double turn : {31.0, -31.0}) {
        side.setAngle(angle + turn);
        path.moveTo(side.p2());
        path.lineTo(side.p1());
    }
}

QPainterPath Stroke::path() const
{
    QPainterPath line(points.first());
    if (points.size() == 1)
        line.lineTo(points.first() + QPointF(0.01, 0)); // a dot
    for (qsizetype i = 1; i + 1 < points.size(); ++i)
        line.quadTo(points[i], (points[i] + points[i + 1]) / 2);
    if (points.size() > 1)
        line.lineTo(points.last());
    if (kind == Pen && ends > 0)
        addArrow(line, QList<QPointF>(points.crbegin(), points.crend()), width);
    if (kind == Pen && ends > 1)
        addArrow(line, points, width);
    return line;
}

void Stroke::draw(QPainter &p) const
{
    if (points.isEmpty())
        return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    if (kind == Highlighter)
        p.setCompositionMode(QPainter::CompositionMode_Multiply);
    p.setPen(QPen(color, width, Qt::SolidLine, kind == Pen ? Qt::RoundCap : Qt::FlatCap, Qt::RoundJoin));
    p.drawPath(path());
    p.restore();
}

bool Stroke::isAt(const QPointF &point, double reach) const
{
    const double most = width / 2 + reach;
    for (qsizetype i = 0; i < points.size(); ++i) {
        const QPointF a = points[qMax<qsizetype>(0, i - 1)], way = points[i] - a;
        const double length = QPointF::dotProduct(way, way);
        const double t = length > 0 ? qBound(0.0, QPointF::dotProduct(point - a, way) / length, 1.0) : 0;
        if (QLineF(point, a + t * way).length() <= most)
            return true;
    }
    return false;
}
