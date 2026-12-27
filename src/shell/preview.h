// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWidget>

class Toplevel;

// Pictures of a program's windows beside its taskbar button: in a row, or in a column if the taskbar is upright.
class Preview : public QWidget
{
    Q_OBJECT
public:
    static Preview *instance();

    // Shows the windows after a short delay. Their middle is at that place along the taskbar.
    void showFor(const QList<Toplevel *> &windows, QScreen *screen, int along, bool now = false);
    void hideSoon();
    void hideNow();
    static constexpr int rest = 500; // ms until a window comes to the front, when something is dragged there

protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;

private:
    Preview();
    void popUp();
    void layOut();
    int at(const QPoint &pos) const; // the card there, or -1
    void refresh();
    QRect closeButton(int i) const;

    struct Item { QPointer<Toplevel> window; QImage image; QRect card; };
    QList<Item> m_items;
    QPointer<QScreen> m_screen;
    int m_anchor = 0, m_hover = -1;
    bool m_hoverClose = false;
    QTimer m_open, m_close, m_live, m_rest;
};
