// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskgrid.h"

#include <QFontMetricsF>
#include <QTextBoundaryFinder>
#include <QtMath>

DeskGrid::DeskGrid(int size, qreal scale) : scale(scale)
{
    const auto px = [scale](int n) { return qRound(n * scale); };
    icon = px(size);
    cell = {px(qMax(75, qFloor(1.0375 * size + 5.9))), px(qFloor(1.0375 * size + 48.92))};
    width = icon + (cell.width() - icon) / 2 * 2; // the same room on both sides
    above = px(2);
    top = px(6);
    line = px(15);
    base = px(12);
    side = px(2);
}

int DeskGrid::next(int size, bool larger) { return qBound(smallest, qRound(larger ? size * 10 / 9.0 : size * 0.9), largest); }

// Names can be parted at spaces, and next to the letters of languages that write without them.
static bool canPart(QChar before, QChar after)
{
    const auto alone = [](QChar c) { return c.script() == QChar::Script_Han || c.script() == QChar::Script_Hiragana || c.script() == QChar::Script_Katakana; };
    return before.isSpace() ? !after.isSpace() : alone(before) || alone(after);
}

QStringList DeskGrid::lines(const QString &name, const QFontMetricsF &font, qreal most) const
{
    const bool whole = most <= 0;
    const qreal room = cell.width() - 2 * side;
    const auto trimmed = [](QString s) {
        while (!s.isEmpty() && s.back().isSpace())
            s.chop(1);
        return s;
    };
    const auto wide = [&](const QString &s) { return font.horizontalAdvance(trimmed(s)) > room; };
    // As much of the beginning as fits with the ending behind it. It never parts a letter from its accents.
    const auto fitting = [&](const QString &s, const QString &ending, qreal width) {
        QTextBoundaryFinder letters(QTextBoundaryFinder::Grapheme, s);
        qsizetype end = qMax(qsizetype(1), letters.toNextBoundary());
        for (qsizetype more; (more = letters.toNextBoundary()) > 0 && font.horizontalAdvance(s.left(more) + ending) <= width;)
            end = more;
        return end;
    };
    const auto cut = [&](const QString &s) { return font.horizontalAdvance(trimmed(s)) > most ? s.left(fitting(s, QStringLiteral("..."), most)) + QStringLiteral("...") : s; };

    QStringList all;
    for (QString rest = name; !rest.isEmpty();) {
        if (!whole && all.size() == 1) {
            all << cut(rest);
            break;
        }
        qsizetype end = 0; // the last place before the edge where it can be parted
        for (qsizetype i = 1; i <= rest.size(); ++i)
            if (i == rest.size() || canPart(rest[i - 1], rest[i])) {
                if (wide(rest.left(i)) && end)
                    break;
                end = i;
                if (wide(rest.left(i)))
                    break;
            }
        QString now = rest.left(end);
        if (wide(now)) {
            if (whole)
                now.truncate(end = fitting(now, {}, room));
            else
                now = cut(now);
        }
        all << now;
        rest.remove(0, end);
    }
    for (QString &l : all)
        l = trimmed(l);
    return all;
}

DeskGrid::Parts DeskGrid::parts(const QString &name, const QFontMetricsF &font, bool whole) const
{
    Parts p;
    p.strip = {0, 0, width, icon + 2 * above};
    p.picture = {(width - icon) / 2, above, icon, icon};
    p.lines = lines(name, font, 0);
    qreal widest = 0;
    for (const QString &l : std::as_const(p.lines))
        widest = qMax(widest, font.horizontalAdvance(l));
    if (!whole) // two lines have to do, and they get no wider than the complete name
        p.lines = lines(name, font, widest);
    const int w = qCeil(widest) + 2 * side;
    p.name = {(width - w) / 2, p.strip.height() + qRound(scale), w, int(p.lines.size()) * line + side};
    return p;
}
