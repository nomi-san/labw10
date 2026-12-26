// SPDX-License-Identifier: GPL-2.0-or-later
// Checks which accent colour is taken from a picture, and that the writing on every accent colour can be read.
// With files as arguments, it prints the colour for each of them.
#include "common/accent.h"

#include <QFileInfo>
#include <QPainter>

#include <cmath>
#include <cstdio>

using namespace Labw10;

static const char *nameOf(const QColor &c)
{
    for (const NamedColor &n : accentColors)
        if (QColor(n.rgb).rgb() == c.rgb())
            return n.name;
    return c.name() == u"#4c4a48" ? "Storm" : "another colour";
}

static double light(const QColor &c)
{
    const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
        std::printf("%-22s %s\n", qPrintable(QFileInfo(QString::fromLocal8Bit(argv[i])).fileName()), nameOf(accentFor(QImage(QString::fromLocal8Bit(argv[i])))));
    int failed = 0;
    const auto check = [&failed](const char *what, bool good) {
        if (!good) {
            ++failed;
            std::printf("FAILED %s\n", what);
        }
    };
    // Every colourful one of the 48 finds itself.
    for (const NamedColor &n : accentColors) {
        QImage i(96, 54, QImage::Format_RGB32);
        i.fill(QColor(n.rgb));
        if (QColor(n.rgb).hsvSaturationF() >= 0.35f)
            check(n.name, accentFor(i).rgb() == QColor(n.rgb).rgb());
        const double l = light(QColor(n.rgb)), contrast = wantsWhite(QColor(n.rgb)) ? 1.05 / (l + 0.05) : (l + 0.05) / 0.05;
        check("writing can be read", contrast >= 3);
        check("white on the taskbar can be read", 1.05 / (light(shadeOf(QColor(n.rgb), -1)) + 0.05) >= 3);
    }
    QImage i(96, 54, QImage::Format_RGB32);
    i.fill(Qt::lightGray);
    check("grey picture", accentFor(i) == QColor(0x4c, 0x4a, 0x48));
    QPainter(&i).fillRect(0, 0, 30, 54, QColor(0xe8, 0x11, 0x23)); // a red part in a grey picture
    check("red part", accentFor(i) == QColor(0xe8, 0x11, 0x23));
    check("default shades", accent(-1).isValid() && shadeOf(QColor(0, 0x78, 0xd7), -1) == QColor(0, 0x5a, 0x9e) && shadeOf(QColor(0, 0x78, 0xd7), 3) == QColor(0xa6, 0xd8, 0xff));
    std::printf("accent colours: %d failed\n", failed);
    return failed;
}
