// SPDX-License-Identifier: GPL-2.0-or-later
// Checks how a piece is cut out of pictures of the screens. Prints what is wrong and returns how many checks failed.
#include "../src/common/capture.h"
#include <QCoreApplication>
#include <cstdio>

static int failed;
static void check(const char *what, bool ok)
{
    if (ok)
        return;
    ++failed;
    printf("wrong: %s\n", what);
}

// Every pixel tells its place: x in red and the lower half of blue, y in green and the upper half of blue.
static QRgb at(int x, int y) { return qRgb(x & 255, y & 255, (x >> 8 & 15) | (y >> 8 & 15) << 4); }

static Capture::Screen screen(const QRect &place, const QSize &pixels, double scale)
{
    QImage i(pixels, QImage::Format_RGB32);
    for (int y = 0; y < i.height(); ++y)
        for (int x = 0; x < i.width(); ++x)
            i.setPixel(x, y, at(x, y));
    i.setDevicePixelRatio(scale);
    return {{}, place, i};
}

static bool same(const QImage &i, const QSize &size, const QPoint &first, double scale)
{
    if (i.size() != size || i.devicePixelRatio() != scale)
        return false;
    for (int y = 0; y < i.height(); ++y)
        for (int x = 0; x < i.width(); ++x)
            if (i.pixel(x, y) != at(first.x() + x, first.y() + y))
                return false;
    return true;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QList<Capture::Screen> all{screen({0, 0, 720, 450}, {1440, 900}, 2), screen({720, 50, 480, 270}, {480, 270}, 1), screen({0, 450, 1093, 614}, {1366, 768}, 1.25)};
    check("all screens", Capture::around(all) == QRect(0, 0, 1200, 1064));
    check("one screen at 200%", same(Capture::cut(all, QRectF(10, 20, 100, 50)), {200, 100}, {20, 40}, 2));
    check("half a point at 200%", same(Capture::cut(all, QRectF(10.5, 20.5, 100, 50)), {200, 100}, {21, 41}, 2));
    check("the whole screen at 200%", same(Capture::cut(all, QRectF(0, 0, 720, 450)), {1440, 900}, {0, 0}, 2));
    check("one screen at 100%", same(Capture::cut(all, QRectF(730, 60, 100, 50)), {100, 50}, {10, 10}, 1));
    check("the whole screen at 125%", same(Capture::cut(all, QRectF(0, 450, 1093, 614)), {1366, 768}, {0, 0}, 1.25));
    check("a piece at 125%", same(Capture::cut(all, QRectF(8, 454, 80, 40)), {100, 50}, {10, 5}, 1.25));
    check("partly outside", same(Capture::cut(all, QRectF(1100, 40, 500, 60)), {100, 50}, {380, 0}, 1));
    check("nowhere", Capture::cut(all, QRectF(1150, 800, 40, 40)).isNull());

    const QImage both = Capture::cut(all, QRectF(620, 0, 200, 100)); // 100 points of the first screen, 100 of the second, which begins 50 further down
    check("over two screens: size", both.size() == QSize(400, 200) && both.devicePixelRatio() == 2);
    check("over two screens: first one", both.pixel(0, 0) == at(1240, 0) && both.pixel(199, 199) == at(1439, 199));
    check("over two screens: no screen", both.pixel(200, 0) == qRgb(0, 0, 0) && both.pixel(399, 98) == qRgb(0, 0, 0));
    check("over two screens: second one", qAbs(qRed(both.pixel(300, 150)) - 50) < 2 && qAbs(qGreen(both.pixel(300, 150)) - 25) < 2);

    QPainterPath shape;
    shape.addPolygon(QPolygonF{{100, 100}, {200, 100}, {200, 200}, {100, 100}});
    const QImage corner = Capture::cut(all, shape);
    check("shape: size", corner.size() == QSize(200, 200) && corner.hasAlphaChannel());
    check("shape: inside", corner.pixel(150, 20) == at(350, 220) && qAlpha(corner.pixel(150, 20)) == 255);
    check("shape: outside", qAlpha(corner.pixel(20, 150)) == 0);
    return failed;
}
