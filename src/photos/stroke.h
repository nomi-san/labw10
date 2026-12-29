// SPDX-License-Identifier: GPL-2.0-or-later
// A line that was drawn on a picture. All numbers are in pixels of the picture.
#pragma once
#include <QColor>
#include <QList>
#include <QPainterPath>
#include <QPointF>

struct Stroke {
    enum Kind { Pen, Highlighter };
    Kind kind = Pen;
    QColor color;
    double width = 4;
    int ends = 0; // with arrows: 1 at its end, 2 at both
    QList<QPointF> points;

    void draw(QPainter &p) const; // The picture can be seen through a highlighter, and it does not get darker where the line crosses itself.
    bool isAt(const QPointF &point, double reach) const;

private:
    QPainterPath path() const;
};
