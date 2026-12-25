// SPDX-License-Identifier: GPL-2.0-or-later
// A popup that belongs to the taskbar, such as the start menu or the calendar.
#pragma once
#include <QWidget>

class QPropertyAnimation;
class QTimer;

// The window is transparent and covers the whole area above the taskbar, but only the popup itself takes
// clicks. A click next to it goes to whatever is there. That also gets the keyboard, and so the popup closes.
class Flyout : public QWidget
{
    Q_OBJECT
public:
    enum Corner { BottomLeft, BottomRight, Above }; // Above: centred over the point set with setAnchor()

    // Takes ownership of content.
    Flyout(QWidget *content, Corner corner, const QString &scope);

    void open(QScreen *screen);
    void toggle(QScreen *screen);
    void dismiss();
    bool isOpen() const { return m_open; }
    QWidget *content() const { return m_content; }
    // Call when the content wants another size.
    void place();
    void setAnchor(int x) { m_anchor = x; }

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
    Corner m_corner;
    int m_anchor = 0;
    bool m_open = false, m_hadFocus = false;
    qint64 m_closedAt = 0;
    QPropertyAnimation *m_slide;
    QTimer *m_drop;
};
