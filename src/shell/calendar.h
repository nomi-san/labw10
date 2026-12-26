// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/scroll.h"
#include <QDate>
#include <QTimer>
#include <QWidget>

// The popup of the taskbar clock.
class Calendar : public QWidget
{
    Q_OBJECT
public:
    Calendar();
    QSize sizeHint() const override { return {360, 459}; }

protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override { m_tick.stop(); }
    void wheelEvent(QWheelEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_mouse = {-1, -1}; update(); }

private:
    QDate firstCell() const;
    QTimer m_tick;
    QDate m_month, m_picked;
    QPoint m_mouse{-1, -1};
    Notches m_notches;
};
