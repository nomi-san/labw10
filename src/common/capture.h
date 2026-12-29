// SPDX-License-Identifier: GPL-2.0-or-later
// Pictures of windows and of whole screens, taken by labwc
#pragma once
#include <QImage>
#include <QList>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <functional>

struct ext_image_capture_source_v1;

namespace Capture {

void prepare(); // Asks labwc what it can do. The answer comes later.
bool isPossible();

// Calls back once, with a null image if there is no picture. The source belongs to this function from now on.
void take(ext_image_capture_source_v1 *source, std::function<void(QImage)> done);

// All screens at the same moment, which takes 20 to 80 ms. A dark one may be missing. The pixels are those of the screen, and the
// device pixel ratio of a picture is the scale of its screen.
struct Screen {
    QPointer<QScreen> screen;
    QRect place; // among all screens
    QImage picture;
};
void screens(std::function<void(const QList<Screen> &)> done);

// Cuts a piece out of them. If it reaches over screens with different scales, the result has the higher one, which is also its device
// pixel ratio. Where no screen is, it is black. Outside of a shape it is transparent.
QImage cut(const QList<Screen> &screens, const QRectF &area);
QImage cut(const QList<Screen> &screens, const QPainterPath &shape);
QRect around(const QList<Screen> &screens); // all of them
QRect pixels(const QRectF &area, double scale); // those that an area touches

} // namespace Capture
