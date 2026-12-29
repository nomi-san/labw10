// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QElapsedTimer>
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

// Moves something evenly along one axis. The wheel sends it to a goal. Two fingers on a touchpad take it along, and when they are
// lifted it runs out.
class Glide : public QAbstractAnimation
{
public:
    explicit Glide(QObject *parent) : QAbstractAnimation(parent) { m_clock.start(); }
    int duration() const override { return -1; }

    bool isRunning() const { return state() == Running; }
    // Runs out so fast that a click only means to stop it
    bool isFast() const { return isRunning() && m_kind == RunOut && qAbs(m_goal - m_at) > 20; }

    void wheel(const QWheelEvent *e, int notch);
    void send(double goal) { begin(Wheel, within(goal)); } // as fast as a turn of the wheel
    double goal() const { return isRunning() && m_kind == Wheel ? m_goal : rest(now()); }

protected:
    virtual double value() const = 0; // where it is while nothing moves, from 0 to most()
    virtual double most() const = 0;
    virtual void take(double at) = 0;
    virtual double rest(double at) const { return at; } // the nearest place where it may stay
    void updateCurrentTime(int time) override;

private:
    enum Kind { Wheel, Fingers, RunOut };
    struct Report { double time, at; };
    double now() const { return isRunning() ? m_at : value(); }
    double within(double at) const { return qBound(0.0, at, most()); }
    void begin(Kind kind, double goal);
    double fingers(double time) const;
    double speed(double time) const;

    QElapsedTimer m_clock;
    QList<Report> m_track;
    double m_ahead = 0; // of m_clock compared with the clock of the reports
    Kind m_kind = Wheel;
    double m_at = 0, m_from = 0, m_goal = 0;
    int m_since = 0;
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
    void uncover(); // shows the thin line for a while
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
    friend class BarGlide;
    friend class Shield;
    enum Part { None, Up, Down, PageUp, PageDown, Thumb };
    QRect thumb() const;
    Part partAt(int y) const;
    void pointerAt(const QPoint &p); // in the widget that it lies in
    void step();
    int most() const { return qMax(0, m_total - m_area.height()); }
    void take(int value);
    void run(QVariantAnimation &a, qreal &value, qreal to);

    const Style m_style;
    QRect m_area;
    int m_total = 0, m_value = 0, m_grab = 0, m_notch = 60;
    Glide *m_glide;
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
