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

// The desktop background of one screen. Clicks go through it to labwc, which shows the desktop menu.
class Wallpaper : public QWidget
{
    Q_OBJECT
public:
    explicit Wallpaper(QScreen *screen);
    void screensMoved(); // one picture across all screens has to be painted again then

protected:
    bool event(QEvent *) override;
    void paintEvent(QPaintEvent *) override; // only if the canvas is not possible

private:
    void paint(QPainter &p); // in pixels
    void paintAgain();       // use this instead of update()
    void change(); // fades to what is shown from now on
    struct Shot { Backdrop::Scene scene; QSize desk; QRect part; }; // what to paint and how large
    Shot shot(const Backdrop::Scene &scene) const;

    Canvas *m_canvas = nullptr;
    QPointer<QScreen> m_screen; // Qt can take it for the one next to it while they are moving
    Backdrop::Scene m_scene;
    QPixmap m_now, m_next; // in the size of the screen, only kept for a moment
    QTimer m_forget;
    QVariantAnimation m_fade;
    double m_part = 0; // how far the fade is
    int m_job = 0;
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
