// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QScrollArea>
#include <QTimer>
#include <QVariantAnimation>

// Counts notches of the wheel, for values that change in steps. Up is positive. On a touchpad, 30 pixels are one notch.
class Notches
{
public:
    int count(const QWheelEvent *e);

private:
    double m_rest = 0;
};

// The scroll bar of Windows 10 apps. It lies over the right edge of an area: a thin line while the mouse moves there, and a full
// bar with arrows while the pointer is over it.
class OverlayBar : public QWidget
{
    Q_OBJECT
public:
    struct Style {
        int size, margin, stay; // stay: how long it can be seen after the mouse has moved, in ms
        QColor ink, line, track;
    };
    static const Style light, dark, start; // for light apps, for the popups of the taskbar, for the start menu

    // It lies in this widget and watches the mouse there.
    OverlayBar(const Style &style, QWidget *in);
    // area: the part of the widget that scrolls, total: how high everything in it is
    void setNumbers(int total, const QRect &area);
    int value() const { return m_value; }
    void setValue(int value);
    void setNotch(int pixels) { m_notch = pixels; } // how far one notch of the wheel goes
    void wheel(QWheelEvent *e);

signals:
    void moved(int value);
    void entered(); // the pointer is no longer over what lies below, or that began to move

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override {}
    void wheelEvent(QWheelEvent *e) override { wheel(e); }
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    friend class Glide;
    friend class Shield;
    enum Part { None, Up, Down, PageUp, PageDown, Thumb };
    QRect thumb() const;
    Part partAt(int y) const;
    void pointerAt(const QPoint &p); // in the widget that it lies in
    void step();
    int most() const { return qMax(0, m_total - m_area.height()); }
    void take(int value);
    void uncover();
    void run(QVariantAnimation &a, qreal &value, qreal to);

    const Style m_style;
    QRect m_area;
    int m_total = 0, m_value = 0, m_grab = 0, m_notch = 60;
    class Glide *m_glide;
    QWidget *m_shield;
    bool m_over = false;
    Part m_part = None, m_down = None;
    qreal m_shown = 0, m_open = 0; // 0 to 1
    QVariantAnimation m_fade, m_grow;
    QTimer m_openSoon, m_closeSoon, m_hideSoon, m_repeat, m_settle;
};

// A scroll area with this bar
class ThinScroll : public QScrollArea
{
    Q_OBJECT
public:
    explicit ThinScroll(QWidget *content, QWidget *parent, const OverlayBar::Style &style);

protected:
    void wheelEvent(QWheelEvent *e) override { m_bar->wheel(e); }
    void resizeEvent(QResizeEvent *) override;

private:
    void refresh();
    OverlayBar *m_bar;
};
