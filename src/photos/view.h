// SPDX-License-Identifier: GPL-2.0-or-later
// Shows a picture: as large as the room for it, or larger, and then it can be moved. At 100%, each of its pixels is one of the screen.
#pragma once
#include <QCursor>
#include <QImage>
#include <QPointF>
#include <QVariantAnimation>
#include <QWidget>
#include <functional>

// What the left mouse button does with the picture instead of moving it. All places are those in the window.
class Tool
{
public:
    virtual ~Tool() = default;
    virtual void paint(QPainter &p) = 0; // over the picture
    virtual void press(const QPointF &at, Qt::KeyboardModifiers keys) = 0;
    virtual void move(const QPointF &at, Qt::KeyboardModifiers keys) = 0; // while it is held down
    virtual void release() = 0;
    virtual QCursor cursor(const QPointF &at) const = 0;
};

class View : public QWidget
{
    Q_OBJECT
public:
    explicit View(QWidget *parent);

    void setPicture(const QImage &picture, const QImage &copy = {}); // copy: see copyFor()
    void change(const QImage &picture); // The next one of a moving picture. The place stays, and nothing is prepared for the size.
    const QImage &picture() const { return m_picture; }
    // It was drawn on or cropped. "same" draws the difference again on what is prepared for the size, so nothing flickers.
    void revise(const QImage &picture, const std::function<void(QPainter &)> &same = {});
    void setText(const QString &text); // instead of a picture
    // The view itself always covers the window, so pixels stay sharp at any scale. margin: what stays free around a fitted picture
    void setRoom(const QRect &room, const QColor &ground, int margin = 0);
    void setTool(Tool *tool);
    QPointF toPicture(const QPointF &at) const;
    QPointF toWindow(const QPointF &point) const;
    double scale() const { return m_zoom / devicePixelRatioF(); } // of the picture, in the pixels that widgets know
    QSize room() const { return pixels().size(); } // in pixels of the screen

    double zoom() const { return m_zoom; } // pixels of the screen for one of the picture
    double least() const { return fitting(m_picture.size(), room()); }
    double most() const;
    bool isFitted() const { return m_fitted; }
    void setZoom(double zoom); // around the middle
    void step(double notches, const QPointF &around, bool smoothly = true); // stops at 100% on the way
    QPointF middle() const { return QRectF(m_room).center(); }
    void fit() { go(least(), middle()); }
    void toggle(const QPointF &around); // between the fitted and the actual size
    void hidePointer(); // until it moves

    static double fitting(const QSize &picture, const QSize &room); // Small ones are not enlarged.
    static QImage copyFor(const QImage &picture, const QSize &room); // a smooth one in the fitted size, or nothing if the picture is not larger

Q_SIGNALS:
    void zoomed();
    void pointed(); // The mouse has moved.

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    bool event(QEvent *) override;

private:
    void paintPicture(QPainter &p);
    QRect pixels() const; // the room
    QRect place() const;  // the whole picture in pixels of the screen
    bool canMove() const;
    void go(double zoom, const QPointF &around, bool smoothly = true);
    void put(double zoom, const QPointF &around);
    void settle();
    void sharpen();
    void point();
    void setHand(bool on);

    QImage m_picture, m_copy; // the copy has exactly the size of place(), when it is ready
    QString m_text;
    QRect m_room, m_all; // without and with the margin
    QColor m_ground;
    Tool *m_tool = nullptr;
    double m_zoom = 1;
    QPointF m_center; // the point of the picture that is in the middle of the room
    bool m_fitted = true, m_moving = false, m_busy = false;
    QPointF m_grab;
    bool m_held = false, m_hidden = false;
    bool m_drawing = false, m_hand = false; // The tool is held down. The space bar is, which moves the picture all the same.
    QVariantAnimation m_way;
    double m_goal = 1;
    QPointF m_around;
};
