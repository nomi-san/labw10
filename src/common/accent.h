// SPDX-License-Identifier: GPL-2.0-or-later
// The accent colour, its shades, and the choice of colours
#pragma once
#include <QColor>
#include <QImage>

namespace Labw10 {

QColor accent(int shade = 0);           // from the settings file; lighter (1 to 3) or darker (-1 to -3)
QColor shadeOf(const QColor &c, int shade);

struct NamedColor { QRgb rgb; const char *name; };
extern const NamedColor accentColors[48];

QColor accentFor(const QImage &picture); // the one of these that fits a picture best
bool wantsWhite(const QColor &back);     // whether white text can be read on it; otherwise it should be black

} // namespace Labw10
