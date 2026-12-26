// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QScrollArea>
#include <QTimer>
#include <QVariantAnimation>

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

signals:
    void moved(int value);
    void entered(); // the pointer is no longer over what lies below

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override {}
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    enum Part { None, Up, Down, PageUp, PageDown, Thumb };
    QRect thumb() const;
    Part partAt(int y) const;
    void pointerAt(const QPoint &p); // in the widget that it lies in
    void step();
    void run(QVariantAnimation &a, qreal &value, qreal to);

    const Style m_style;
    QRect m_area;
    int m_total = 0, m_value = 0, m_grab = 0;
    bool m_over = false;
    Part m_part = None, m_down = None;
    qreal m_shown = 0, m_open = 0; // 0 to 1
    QVariantAnimation m_fade, m_grow;
    QTimer m_openSoon, m_closeSoon, m_hideSoon, m_repeat;
};

// A scroll area with this bar
class ThinScroll : public QScrollArea
{
    Q_OBJECT
public:
    explicit ThinScroll(QWidget *content, QWidget *parent, const OverlayBar::Style &style);

protected:
    bool event(QEvent *e) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void refresh();
    OverlayBar *m_bar;
};
