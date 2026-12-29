// SPDX-License-Identifier: GPL-2.0-or-later
#include "sheet.h"

#include <QPainter>
#include <QTransform>

static QImage turned(const QImage &i, int turns) { return turns & 3 ? i.transformed(QTransform().rotate(90 * (turns & 3))) : i; }

// Where a point of a picture with this size is after it was turned
static QPointF turned(QPointF p, QSizeF size, int turns)
{
    for (int i = 0; i < (turns & 3); ++i) {
        p = {size.height() - p.y(), p.x()};
        size.transpose();
    }
    return p;
}
static QRect turned(const QRect &r, const QSize &size, int turns)
{
    const QPointF a = turned(QPointF(r.topLeft()), size, turns), b = turned(QPointF(r.topLeft()) + QPointF(r.width(), r.height()), size, turns);
    return QRectF(a, b).normalized().toRect();
}

bool Sheet::State::operator==(const State &o) const
{
    return part == o.part && turns == o.turns && strokes.size() == o.strokes.size()
        && std::equal(strokes.begin(), strokes.end(), o.strokes.begin(), [](const Stroke &a, const Stroke &b) { return a.color == b.color && a.width == b.width && a.points == b.points; });
}

Sheet::Sheet(const QImage &original) : m_original(original), m_states{{original.rect(), 0, {}}} { make(); }

void Sheet::takeOut(const QImage &original)
{
    m_original = original;
    make();
}

void Sheet::make()
{
    const State &s = now();
    if (m_base.isNull() || m_basePart != s.part || m_baseTurns != s.turns) {
        m_base = {};
        m_base = turned(s.part == m_original.rect() ? m_original : m_original.copy(s.part), s.turns);
        m_basePart = s.part;
        m_baseTurns = s.turns;
    }
    m_picture = m_base;
    if (s.strokes.isEmpty())
        return;
    QPainter p(&m_picture);
    for (const Stroke &stroke : s.strokes)
        stroke.draw(p);
}

void Sheet::add(const State &state)
{
    if (m_saved > m_at)
        m_saved = -1; // That state can no longer be reached.
    m_states.resize(m_at + 1);
    m_states << state;
    ++m_at;
}

void Sheet::draw(const Stroke &stroke)
{
    State s = now();
    s.strokes << stroke;
    add(s);
    QPainter p(&m_picture);
    stroke.draw(p);
}

void Sheet::erase(qsizetype stroke)
{
    State s = now();
    s.strokes.removeAt(stroke);
    add(s);
    make();
}

void Sheet::clear()
{
    if (now().strokes.isEmpty())
        return;
    State s = now();
    s.strokes.clear();
    add(s);
    make();
}

void Sheet::cut(const QRect &part, int turns)
{
    State s = now();
    const QSize before = m_picture.size(), after = turns & 1 ? before.transposed() : before;
    const QRect inside = part & QRect({}, after);
    if (inside.isEmpty() || (inside.size() == before && !(turns & 3)))
        return;
    // back through what was done before
    const QRect here = turned(inside, after, -turns), base = turned(here, before, -s.turns);
    s.part = base.translated(s.part.topLeft());
    s.turns = (s.turns + turns) & 3;
    for (Stroke &stroke : s.strokes)
        for (QPointF &p : stroke.points)
            p = turned(p, before, turns) - inside.topLeft();
    add(s);
    make();
}

void Sheet::undo()
{
    if (!canUndo())
        return;
    --m_at;
    make();
}

void Sheet::redo()
{
    if (!canRedo())
        return;
    ++m_at;
    make();
}
