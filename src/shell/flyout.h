// SPDX-License-Identifier: GPL-2.0-or-later
// A popup that belongs to the taskbar, such as the start menu or the calendar.
#pragma once
#include <QElapsedTimer>
#include <QWidget>

class Entrance;
class QTimer;

// The window is as wide as the popup, and as high as there is room, but only the popup itself takes clicks. A click next to it goes to
// whatever is there. That also gets the keyboard, and so the popup closes. The window could not be lower: the popup may become higher
// while it is open, and labwc does not tell a pointer that rests where it is in a window that has moved below it.
class Flyout : public QWidget
{
    Q_OBJECT
public:
    // At the start button, the tray, or with its middle at a point of the taskbar. AtSide is at the tray too, but comes in from the
    // side of the screen, and the others out of the taskbar.
    enum Place { AtStart, AtTray, AtSide, AtAnchor };

    // Takes ownership of content.
    Flyout(QWidget *content, Place place, const QString &scope);

    void open(QScreen *screen, bool atOnce = false); // at once: it does not move
    void toggle(QScreen *screen);
    void dismiss();
    bool isOpen() const { return m_open; }
    QWidget *content() const { return m_content; }
    // Call when the content wants another size.
    void place();
    void setAnchor(int along) { m_anchor = along; } // that point, or how far from the start button it begins

    static void dismissAll(const Flyout *except = nullptr);

Q_SIGNALS:
    void openChanged(bool open);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool event(QEvent *) override;

private:
    void focusMoved(QWindow *to);
    void dropPictures();

    QWidget *m_content;
    Place m_place;
    int m_anchor = 0;
    bool m_open = false, m_hadFocus = false;
    QElapsedTimer m_closed; // Not the time of day. That can be set back by hours, for example when the network is there.
    Entrance *m_entrance;
    QTimer *m_drop;
};
