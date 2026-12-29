// SPDX-License-Identifier: GPL-2.0-or-later
// The panel of Win+V: what was copied lately. A click pastes it into the program that was in use.
#pragma once
#include <QPixmap>
#include <QPointer>
#include <QWidget>

class OverlayBar;
class Toplevel;

class ClipPanel : public QWidget
{
    Q_OBJECT
public:
    ClipPanel();
    QSize sizeHint() const override;
    void reset(); // before it opens

    // Its upper left corner for a text cursor there, or for none. The room is the screen without the taskbar.
    static QPoint placeFor(const QRect &cursor, const QRect &room);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { refresh(); }
    void hideEvent(QHideEvent *) override { m_shadow = {}; }
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override; // the tips of the menu

private:
    enum Part { Nothing, Cross, TurnOn, Item, More };
    struct Spot {
        Part part = Nothing;
        quint64 number = 0; // of the entry
        bool operator==(const Spot &) const = default;
    };
    Spot spotAt(const QPoint &p) const;
    QRect rowOf(qsizetype i) const;
    void point(const QPoint &p);
    void leave();
    bool hasMenus() const; // They would take the keyboard from the other window.
    void refresh();
    void choose(qsizetype i);
    void paintEntries(QPainter &p);
    void paintHint(QPainter &p);
    void menu(quint64 number, const QPoint &at);
    void paste(quint64 number, bool plain);
    void remove(quint64 number);

    OverlayBar *m_bar;
    QPointer<Toplevel> m_into; // the window that was in use, if it is not one of the shell
    quint64 m_chosen = 0; // the entry that Enter pastes
    qsizetype m_row = 0; // where it is in the list
    Spot m_pressed, m_hot;
    QPoint m_mouse{-1, -1};
    QPixmap m_shadow;
};
