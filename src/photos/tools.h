// SPDX-License-Identifier: GPL-2.0-or-later
// Drawing on the picture and cropping it
#pragma once
#include "stroke.h"
#include "view.h"

#include <QObject>
#include <functional>

class Sheet;

class Drawer : public QObject, public Tool
{
    Q_OBJECT
public:
    enum What { Pen, Highlighter, Eraser };
    struct Tip {
        QColor color;
        int size = 4, ends = 0;
    };
    static constexpr std::pair<int, int> sizes[] = {{1, 24}, {12, 64}}; // of both, as in Windows

    Drawer(View *view, QObject *parent) : QObject(parent), m_view(view) {}
    What what = Pen;
    Tip tips[2];
    double unit = 1;  // how many pixels of the picture a pen of the size 1 covers
    const Sheet *sheet = nullptr;

    void paint(QPainter &p) override;
    void press(const QPointF &at, Qt::KeyboardModifiers keys) override;
    void move(const QPointF &at, Qt::KeyboardModifiers keys) override;
    void release() override;
    QCursor cursor(const QPointF &at) const override;

Q_SIGNALS:
    void drawn(const Stroke &stroke);
    void erased(qsizetype stroke);

private:
    void erase(const QPointF &at);
    View *m_view;
    Stroke m_now;
    QList<QPointF> m_free; // the points without the shift key, which makes the line straight
};

class Cropper : public QObject, public Tool
{
    Q_OBJECT
public:
    Cropper(View *view, QObject *parent) : QObject(parent), m_view(view) {}
    void begin(const QSize &picture);
    void turn(int turns); // The picture has turned by this many quarters.
    void setRatio(double ratio); // width / height, or 0 for any
    QRect part() const;

    void paint(QPainter &p) override;
    void press(const QPointF &at, Qt::KeyboardModifiers keys) override;
    void move(const QPointF &at, Qt::KeyboardModifiers keys) override;
    void release() override;
    QCursor cursor(const QPointF &at) const override;

private:
    struct Side { int x, y; }; // -1, 0 or 1. Both 0: inside, which moves all of it
    bool find(const QPointF &at, Side *side) const;
    QPointF handle(const Side &side) const; // in the picture
    View *m_view;
    QSizeF m_all;
    QRectF m_part;
    double m_ratio = 0;
    bool m_held = false;
    Side m_side{0, 0};
    QPointF m_grab; // from the pointer to what it holds
};
