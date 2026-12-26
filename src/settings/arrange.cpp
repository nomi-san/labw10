// SPDX-License-Identifier: GPL-2.0-or-later
#include "arrange.h"

#include <climits>

namespace Arrange {

static bool touches(const QRect &a, const QRect &b)
{
    const bool besideEachOther = (a.right() + 1 == b.x() || b.right() + 1 == a.x()) && a.y() <= b.bottom() && b.y() <= a.bottom();
    const bool aboveEachOther = (a.bottom() + 1 == b.y() || b.bottom() + 1 == a.y()) && a.x() <= b.right() && b.x() <= a.right();
    return besideEachOther || aboveEachOther;
}

QPoint beside(const QRect &r, const QList<QRect> &others, int nearly)
{
    if (others.isEmpty())
        return {0, 0};
    const auto snap = [nearly](int at, std::initializer_list<int> lines) {
        for (int l : lines)
            if (qAbs(at - l) <= nearly)
                return l;
        return at;
    };
    QPoint best;
    qint64 nearest = LLONG_MAX;
    const auto consider = [&](const QPoint &p) {
        const QRect here(p, r.size());
        for (const QRect &o : others)
            if (here.intersects(o))
                return;
        const qint64 dx = p.x() - r.x(), dy = p.y() - r.y(), d = dx * dx + dy * dy;
        if (d < nearest) {
            nearest = d;
            best = p;
        }
    };
    for (const QRect &o : others) {
        // along the side, at least a quarter of the smaller screen has to touch, so that the pointer finds the way
        const int least = qMax(1, qMin(o.height(), r.height()) / 4), across = qMax(1, qMin(o.width(), r.width()) / 4);
        const int y = snap(qBound(o.y() - r.height() + least, r.y(), o.bottom() + 1 - least), {o.y(), o.bottom() + 1 - r.height(), o.y() + (o.height() - r.height()) / 2});
        const int x = snap(qBound(o.x() - r.width() + across, r.x(), o.right() + 1 - across), {o.x(), o.right() + 1 - r.width(), o.x() + (o.width() - r.width()) / 2});
        for (int yy : {y, o.y(), o.bottom() + 1 - r.height()}) {
            consider({o.right() + 1, yy});
            consider({o.x() - r.width(), yy});
        }
        for (int xx : {x, o.x(), o.right() + 1 - r.width()}) {
            consider({xx, o.bottom() + 1});
            consider({xx, o.y() - r.height()});
        }
    }
    if (nearest == LLONG_MAX) { // no free place next to any of them
        int right = 0;
        for (const QRect &o : others)
            right = qMax(right, o.right() + 1);
        best = {right, others.first().y()};
    }
    return best;
}

QList<QRect> join(QList<QRect> all, int moved, int nearly)
{
    // The others first, starting with the one closest to 0,0, then the moved one
    QList<int> order;
    for (int i = 0; i < all.size(); ++i)
        if (i != moved)
            order << i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return all[a].topLeft().manhattanLength() < all[b].topLeft().manhattanLength(); });
    if (moved >= 0)
        order << moved;
    QList<QRect> placed;
    while (!order.isEmpty()) {
        qsizetype next = 0;
        if (!placed.isEmpty())
            for (qsizetype k = 0; k < order.size(); ++k) // those that already touch keep their place
                if (order[k] != moved && std::any_of(placed.cbegin(), placed.cend(), [&](const QRect &p) { return touches(p, all[order[k]]); })) {
                    next = k;
                    break;
                }
        const int i = order.takeAt(next);
        const bool fits = !placed.isEmpty() && std::any_of(placed.cbegin(), placed.cend(), [&](const QRect &p) { return touches(p, all[i]); })
            && std::none_of(placed.cbegin(), placed.cend(), [&](const QRect &p) { return p.intersects(all[i]); });
        if (!placed.isEmpty() && (!fits || i == moved))
            all[i].moveTopLeft(beside(all[i], placed, i == moved ? nearly : 0));
        placed << all[i];
    }
    QPoint corner = all.isEmpty() ? QPoint() : all.first().topLeft();
    for (const QRect &r : std::as_const(all))
        corner = {qMin(corner.x(), r.x()), qMin(corner.y(), r.y())};
    for (QRect &r : all)
        r.translate(-corner);
    return all;
}

QList<QRect> resized(QList<QRect> all, int index, const QSize &size)
{
    const QRect old = all[index];
    const int wider = size.width() - old.width(), higher = size.height() - old.height();
    for (int i = 0; i < all.size(); ++i) {
        if (i == index)
            continue;
        if (all[i].x() > old.right())
            all[i].translate(wider, 0);
        else if (all[i].y() > old.bottom())
            all[i].translate(0, higher);
    }
    all[index].setSize(size);
    return join(all, -1);
}

} // namespace Arrange
