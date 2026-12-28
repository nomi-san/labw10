// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/backdrop.h"

#include <QPixmap>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

class Canvas;

// The desktop background of one screen. Icons lie on it, see DeskView. Their places are in pixels of the screen here.
class Wallpaper : public QWidget
{
    Q_OBJECT
public:
    explicit Wallpaper(QScreen *screen);
    void screensMoved(); // one picture across all screens has to be painted again then
    QScreen *onScreen() const { return m_screen; }
    void letFollow(QWidget *w); // shows nothing of this window before the background is there, so that it does not stand on a black screen

protected:
    bool event(QEvent *) override;
    void paintEvent(QPaintEvent *) override; // only if the canvas is not possible
    virtual void paintIcons(QPainter &, const QRegion &) = 0;
    virtual QList<QRect> iconAreas() const = 0;
    virtual bool drawsElsewhere() const = 0; // also beside the icon areas, for the moment
    void paintAgain(const QRegion &r);       // use this instead of update()
    QRect pixels(const QRect &r) const;      // of a part of the window
    QRect part(const QRect &pixels) const;   // the other way round

private:
    void paint(QPainter &p, const QRegion &dirty); // in pixels
    void appear();
    void change(); // fades to what is shown from now on
    void read();
    void fadeTo(const QPixmap &next);
    void keepPatches();
    QPixmap recall() const;
    struct Shot { Backdrop::Scene scene; QSize desk; QRect part; QString keep; }; // what to paint and how large
    Shot shot(const Backdrop::Scene &scene) const;
    bool isComplete() const { return m_complete == pixels(rect()).size(); }

    Canvas *m_canvas = nullptr;
    QPointer<QScreen> m_screen; // Qt can take it for the one next to it while they are moving
    Backdrop::Scene m_scene;
    // In the size of the screen, and so only kept for a moment. Afterwards the patches behind the icons are enough to paint one of
    // them again, and the canvas still holds the rest.
    QPixmap m_now, m_next;
    struct Patch { QRect at; QImage picture; };
    QList<Patch> m_patches;
    QRegion m_patched;
    QSize m_complete; // the window has been painted in this size, in pixels
    bool m_there = false; // for the first time
    QList<QPointer<QWidget>> m_followers;
    QTimer m_forget;
    QVariantAnimation m_fade;
    double m_part = 0; // how far the fade is
    bool m_reading = false, m_again = false; // a picture in another thread, and whether there is a new one meanwhile
};

// The "Activate Windows" joke. Shown on top of everything and ignores the mouse.
class Watermark : public QWidget
{
    Q_OBJECT
public:
    explicit Watermark(QScreen *screen);
    // Shows or hides itself according to the "watermark" setting: off, windows or linux.
    void reload();

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString m_title, m_text;
};
