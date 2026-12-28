// SPDX-License-Identifier: GPL-2.0-or-later
// What the desktop and the lock screen show, and how a picture is placed on a screen. The Settings app uses the same code.
#pragma once
#include <QColor>
#include <QImage>

namespace Backdrop {

enum Fit { Fill, Contain, Stretch, Tile, Center, Span };

struct Scene {
    QString file; // empty: only the colour
    Fit fit = Fill;
    QColor color;
    double dark = 0; // a black layer in front of it, up to 1
    bool operator==(const Scene &) const = default;
};

Fit fitNamed(const QString &name); // fill, fit, stretch, tile, center or span, as in the settings file
QString nameOf(Fit fit);
QString kind();                    // picture, color, slideshow or spotlight
Scene scene();                     // from the settings file. A slideshow brings its own picture.
QString ownPicture();              // the one that was installed, or nothing
QString lockPicture();             // what the lock screen shows, which has settings of its own
QString ownLockPicture();
bool isPicture(const QString &file);
QStringList patterns();            // *.jpg and so on

// desk: the size of the screen, or of all screens together for Span. part: what this screen shows of it. Both in pixels.
// zoom: smaller than 1 for a preview. copy: the same picture with fewer pixels (see Thumbs), which takes the place of a large file
QImage paint(const Scene &scene, const QSize &desk, const QRect &part, double zoom = 1, const QImage &copy = {});

// The same, but the result stays in a file for the next time. Then it takes 10 ms, and reading a large photo more than half a second.
// keep: a name for the file, such as the one of the screen. Without it no file is used. labwc shows the file while the desktop starts.
QImage paintKept(const Scene &scene, const QSize &desk, const QRect &part, const QString &keep);

} // namespace Backdrop
