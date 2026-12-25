// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPixmap>
#include <QWidget>

// The wallpaper of one screen. Clicks go through it to labwc, which shows the desktop menu.
class Wallpaper : public QWidget
{
    Q_OBJECT
public:
    explicit Wallpaper(QScreen *screen);
    void reload();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    QImage m_image;
    QPixmap m_scaled;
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
