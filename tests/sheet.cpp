// SPDX-License-Identifier: GPL-2.0-or-later
// Cropping, turning and drawing: the result is the same as if each step had changed the pixels themselves, and every step can be taken back
#include "photos/sheet.h"

#include <QGuiApplication>
#include <QPainter>
#include <QRandomGenerator>
#include <QTransform>
#include <cstdio>

static int wrong = 0;
static void check(const QByteArray &what, bool ok)
{
    if (!ok) {
        ++wrong;
        std::printf("WRONG: %s\n", what.constData());
    }
}

static QImage noise(int w, int h, uint seed)
{
    QImage i(w, h, QImage::Format_RGB32);
    QRandomGenerator r(seed);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            i.setPixel(x, y, r.generate() | 0xff000000);
    return i;
}

static QImage turned(const QImage &i, int turns) { return i.transformed(QTransform().rotate(90 * turns)); }

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    const QGuiApplication app(argc, argv);
    QRandomGenerator r(3);
    for (int run = 0; run < 300; ++run) {
        const QImage first = noise(r.bounded(20, 90), r.bounded(20, 90), uint(run));
        Sheet s(first);
        QList<QImage> all{first};
        for (int step = 0; step < 6; ++step) {
            const int turns = r.bounded(4);
            const QImage before = turned(all.last(), turns);
            const int x = r.bounded(before.width()), y = r.bounded(before.height()), w = r.bounded(1, before.width() - x + 1), h = r.bounded(1, before.height() - y + 1);
            const QRect part = r.bounded(3) ? QRect(x, y, w, h) : before.rect();
            const QImage now = before.copy(part);
            s.cut(part, turns);
            if (part == before.rect() && !turns)
                continue; // no step
            all << now;
            check("cut " + QByteArray::number(run), s.picture() == now);
        }
        for (qsizetype i = all.size() - 2; i >= 0; --i) {
            s.undo();
            check("undo " + QByteArray::number(run), s.picture() == all[i]);
        }
        check("no more to take back", !s.canUndo() && s.isOriginal() && !s.isChanged());
        for (qsizetype i = 1; i < all.size(); ++i) {
            s.redo();
            check("redo " + QByteArray::number(run), s.picture() == all[i]);
        }
        check("no more to do again", !s.canRedo());
    }

    // Lines
    const QImage white = [] { QImage i(300, 200, QImage::Format_RGB32); i.fill(Qt::white); return i; }();
    const Stroke line{Stroke::Pen, Qt::red, 6, 0, {{50, 50}, {150, 50}}}, mark{Stroke::Highlighter, Qt::yellow, 20, 0, {{50, 100}, {150, 100}}}, arrow{Stroke::Pen, Qt::blue, 4, 1, {{20, 150}, {120, 150}}};
    Sheet s(white);
    s.draw(line);
    check("a line", s.picture().pixel(100, 50) == qRgb(255, 0, 0) && s.picture().pixel(100, 60) == qRgb(255, 255, 255) && white.pixel(100, 50) == qRgb(255, 255, 255));
    s.draw(mark);
    s.draw(mark);
    check("a highlighter stays light", s.picture().pixel(100, 100) == qRgb(255, 255, 0));
    s.draw({Stroke::Highlighter, Qt::yellow, 20, 0, {{100, 40}, {100, 60}}});
    check("red under yellow stays red", s.picture().pixel(100, 50) == qRgb(255, 0, 0));
    s.draw(arrow);
    check("the arrow is at the end", s.picture().pixel(108, 143) == qRgb(0, 0, 255) && s.picture().pixel(108, 157) == qRgb(0, 0, 255) && s.picture().pixel(30, 143) == qRgb(255, 255, 255));
    const QImage before = s.picture();
    s.cut({40, 30, 100, 100}, 0);
    check("lines move with the picture", s.picture() == before.copy(40, 30, 100, 100));
    check("a line is found", s.strokes()[0].isAt({60, 20}, 1) && !s.strokes()[0].isAt({60, 30}, 1));
    s.cut(QRect(0, 0, 100, 100), 1);
    check("lines turn with the picture", s.picture().pixel(100 - 21, 60) == qRgb(255, 0, 0));
    s.undo();
    s.undo();
    check("and back", s.picture() == before && s.isChanged());
    s.setSaved();
    check("saved", !s.isChanged());
    s.undo();
    check("another state than the saved one", s.isChanged());
    s.draw(line);
    check("the saved one is gone", s.isChanged() && !s.canRedo());
    s.erase(0);
    check("erased", s.strokes().size() == 4);
    s.clear();
    check("all erased", s.picture() == white && s.canUndo());
    Sheet t(white);
    t.cut(QRect(0, 0, 200, 300), 1);
    check("only turned", t.onlyTurned() == 1);
    t.cut(QRect(0, 0, 300, 200), 1);
    check("only turned twice", t.onlyTurned() == 2);
    t.cut(QRect(0, 0, 100, 100), 0);
    check("also cropped", !t.onlyTurned());
    s.putAway();
    s.takeOut(white);
    s.undo();
    check("put away and taken out", s.strokes().size() == 4 && s.picture() != white);
    std::printf("%d wrong\n", wrong);
    return qMin(wrong, 100);
}
