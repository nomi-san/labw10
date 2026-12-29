// SPDX-License-Identifier: GPL-2.0-or-later
// Snips of the screen. Win+Shift+S freezes all screens and shows a bar with four ways to cut a piece out of them. Print and Alt+Print
// take the screens or the window in use at once.
#pragma once
#include "common/capture.h"
#include "common/toplevels.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QTimer>
#include <QVariantAnimation>

class SnipView;

class SnipTool : public QObject
{
    Q_OBJECT
public:
    static SnipTool *instance();

    // What comes after "labw10-shell snip": nothing or a number of seconds for the bar, "screens" or "window"
    bool run(const QString &what);
    void saveScreens(); // as a file in Pictures/Screenshots
    void cancel(); // the bar and one that waits, at once

private:
    friend class SnipView;
    enum Button { Rectangle, Freeform, Window, Full, Close, ButtonCount }; // the first three stay chosen
    SnipTool();
    void open();
    void show(const QList<Capture::Screen> &screens);
    void leave();
    void take(const QImage &picture);
    void update();
    bool isHeld(); // The key is still down and repeats.

    // Places are among all screens.
    void choose(int button);
    void press(const QPointF &at);
    void move(const QPointF &at);
    void release(const QPointF &at);
    void light(const QRectF &area);
    QRectF windowAt(const QPointF &at) const;

    QList<Capture::Screen> m_screens; // frozen
    QList<Toplevels::Place> m_windows;
    QList<SnipView *> m_views; // one for each screen, the main one first. Duplicated screens share one.
    QTimer m_later;
    QElapsedTimer m_key;
    uint m_turn = 0; // An answer that comes after cancel() belongs to an older one.

    int m_mode = Rectangle;
    bool m_drawing = false, m_leaving = false, m_flash = false;
    QPointF m_from;
    QRectF m_area; // what stays bright
    QPainterPath m_shape; // the same for Freeform
    QVariantAnimation m_motion;
    double m_dark = 0, m_bar = 0, m_line = 1, m_white = 0; // 0 to 1
};
