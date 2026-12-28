// SPDX-License-Identifier: GPL-2.0-or-later
// Colours and fonts of modern Windows apps, measured on Windows 10 22H2.
#pragma once
#include "data.h"

#include <QPainter>

namespace Ui {

// Windows makes its greys from black at a few strengths, and from white in dark windows.
struct Theme {
    QColor base, window, side, popup, popupLine, field;
};
inline const Theme light{Qt::black, Qt::white, QColor(0xe6, 0xe6, 0xe6), QColor(0xf2, 0xf2, 0xf2), QColor(0xd1, 0xd1, 0xd1), QColor(0xff, 0xff, 0xff, 0x66)};
inline const Theme dark{Qt::white, Qt::black, QColor(0x1f, 0x1f, 0x1f), QColor(0x2b, 0x2b, 0x2b), QColor(0x76, 0x76, 0x76), QColor(0, 0, 0, 0x66)};
// Dark windows come together with the dark mode for all programs.
inline const Theme &theme() { return light; }

// 100: text, 80: outlines, 60: grey text, 40: thin outlines and greyed-out text, 20: buttons, 10: the pointer rests here
QColor ink(int percent);

// Lighter (1 to 3) and darker (-1 to -3) shades of the accent colour
QColor accent(int shade = 0);

// Text is smoothed in grey and keeps its natural width, which comes closest to Windows for dark text on white.
QFont font(int px, int weight = QFont::Normal);
inline constexpr int body = 14, small = 12;
int widthOf(const QFont &f, const QString &text);

// One line. corner is the upper left corner of its box, which is as high as in Windows, such as 19 px for 14 px text.
void line(QPainter &p, const QPointF &corner, const QString &text);

// Text that wraps, cut off with "..." after so many lines. Returns the height of its box. Without a painter it only measures.
int paragraph(QPainter *p, int px, const QRect &r, const QString &text, int most = 9999, int weight = QFont::Normal);

// The value of a slider in a box above its thumb. thumb is the middle of the upper edge. Returns the place of the box. Without a
// painter it only measures.
QRectF valueTip(QPainter *p, const QPointF &thumb, int value, const QColor &ground, const QColor &edge, const QColor &text, qreal dpr);

// A headline whose first letter starts exactly at x, without the room that letters usually have in front of them.
void headline(QPainter &p, const QFont &f, const QPointF &corner, const QString &text);

} // namespace Ui
