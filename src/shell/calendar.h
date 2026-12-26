// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/scroll.h"
#include <QDate>
#include <QPixmap>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

// The popup of the taskbar clock. A click on its title goes from the days of a month to the months of a year, and from there to
// the years. All three pages scroll by whole rows, so the days by weeks.
class Calendar : public QWidget
{
    Q_OBJECT
public:
    Calendar();
    QSize sizeHint() const override { return {360, 459}; }

protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_mouse = {-1, -1}; update(); }

private:
    friend class Rows;
    enum Page { Days, Months, Years };
    struct Grid { QRect area; int columns, rows; double pitch; }; // pitch: from one row to the next
    Grid grid() const;

    // The entries of a page are numbered from its first one, 100 years ago. The last one is 100 years ahead.
    QDate first() const { return m_page == Days ? m_firstWeek : m_firstYear; }
    QDate dateOf(int entry) const;
    int entryOf(const QDate &date) const;
    int entryAt(const QPoint &p) const; // or -1
    // The first day of the month, year or decade that a date belongs to. The title of the page names it, and all others are grey.
    static QDate titleOf(Page page, const QDate &date);
    QDate titleAt(double at) const; // the title when the page has moved this far
    double placeOf(const QDate &date) const; // how far to move the page for the row of this date to be the first
    double most() const;

    void open(Page page, const QDate &date);
    void go(const QDate &date);
    void paintPage(QPainter &p) const;
    QPixmap picture() const;

    QDate m_firstYear, m_firstWeek; // the days begin with the whole week
    Page m_page = Days;
    double m_at = 0; // how far the page has moved, in pixels
    QDate m_picked;
    QPoint m_mouse{-1, -1};
    QTimer m_tick;
    Notches m_notches;
    class Rows *m_rows;
    QVariantAnimation m_change; // to another page, in ms
    QPixmap m_old, m_new;
    bool m_closer = false; // to a page with shorter times
};
