// SPDX-License-Identifier: GPL-2.0-or-later
// Where the parts of a desktop icon are, in pixels of the screen. The sizes fit Windows 10, measured with icons of 16 to 256 px.
#pragma once
#include <QRect>
#include <QStringList>

class QFontMetricsF;

struct DeskGrid
{
    DeskGrid() = default;
    DeskGrid(int size, qreal scale);

    static constexpr int smallest = 16, largest = 256;
    static int next(int size, bool larger); // the steps of Ctrl and the mouse wheel

    qreal scale = 1;
    int icon = 0;  // the longer side of its picture
    QSize cell;    // from one icon to the next one
    int width = 0; // of the icon. The cell can be a little wider.
    int above = 0; // room above and below the picture
    int top = 0;   // free above the first row. A cell has more room than that at its bottom, so there are as many rows as without it.
    int line = 0, base = 0; // of the name: height of a line, and where the letters stand in it
    int side = 0;  // room beside the name

    // Seen from the upper left corner of the icon. "whole": with the complete name, as Windows shows it for the chosen icon.
    struct Parts {
        QRect picture, strip, name; // the strip is what can be clicked around the picture
        QStringList lines;
        QRect all() const { return strip | name; }
        bool contains(const QPoint &p) const { return strip.contains(p) || name.contains(p) || (name.isValid() && p.y() < name.top() && p.y() > strip.bottom() && p.x() >= name.left() && p.x() <= name.right()); }
    };
    Parts parts(const QString &name, const QFontMetricsF &font, bool whole) const;

private:
    QStringList lines(const QString &name, const QFontMetricsF &font, qreal most) const; // at most two that are not wider than this, or the complete name for 0
};
