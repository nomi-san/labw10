// SPDX-License-Identifier: GPL-2.0-or-later
// How a popup of the taskbar comes in.
#pragma once
#include <QColor>
#include <QImage>
#include <QPointer>
#include <QVariantAnimation>
#include <QWidget>
#include <QWindow>

// A popup with parts that have a longer way than the rest of it, such as the rows of a list.
class InParts
{
public:
    struct Part {
        QRect place;
        QWidget *of; // that draws it
    };
    struct Parts {
        QRect field; // where they move
        QColor ground; // what is to be seen there between them
        QList<Part> list;
    };
    virtual Parts parts() const = 0;

protected:
    ~InParts() = default;
};

// Lies over the popup on the way, and shows a picture of it. To draw the popup itself for every step would take too long. That one is
// in its place from the beginning, where it takes the mouse and the keyboard.
class Entrance : public QWidget
{
public:
    Entrance(QWidget *popup, QWidget *window);
    void begin(bool fromSide); // from the side of the screen, or else out of the taskbar
    void end();

protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void take();
    void prepare();
    void followMouse();
    void arrange(double time);
    QRect pixels(const QRect &r) const;

    QWidget *m_popup;
    QVariantAnimation m_run;
    QPointer<QWindow> m_heard;
    bool m_first = false, m_side = false;
    QPoint m_from; // the direction that it comes from

    QImage m_picture, m_moved; // the popup, and the same with its parts on the way
    QRect m_area; // where it was when they were made, and the scale at that time
    qreal m_dpr = 1;
    QPoint m_start; // The pictures begin at this point of the window, a little before the popup, where a whole pixel begins.
    InParts::Parts m_parts;
    QPoint m_mouse, m_drawnMouse; // where it is, and where it was when they were made
};
