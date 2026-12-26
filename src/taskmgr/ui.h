// SPDX-License-Identifier: GPL-2.0-or-later
// Colours, fonts and text of Task Manager, as in the theme of Windows 10.
#pragma once
#include "common/data.h"

#include <QPainter>

namespace Ui {

inline const QColor line(0xa0a0a0), tabLine(0xd9d9d9), edge(0xf0f0f0), headline(0x1f59c3), columnTitle(0x4c607a), label(0x707070), chosen(0xcde8ff), touched(0xe5f3ff);

// The colours behind numbers. 0 is for headlines of groups, 1 for a number that is zero, 9 for the largest ones.
QColor heat(int level);
inline const QColor heatLine(0xead5a0), heatLineChosen(0xdae2e3), heatLineTouched(0xede4cc);

QFont font(int px, int weight = QFont::Normal);

// Windows gives a line of text this height, and the letters stand so far below its top, for the sizes that Task Manager has.
int lineHeight(int px);
int ascent(int px);

// One line in the middle of a box from top to bottom, cut off with "..." if it is too long. Classic windows of Windows keep a
// little room beside a text, see overhang() below.
void text(QPainter &p, const QRectF &box, Qt::Alignment horizontal, const QString &text);
int widthOf(const QFont &f, const QString &text);

// Room that Windows leaves on both sides of a text
inline int overhang(int px) { return px / 6; }

} // namespace Ui
