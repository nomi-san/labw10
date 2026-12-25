// SPDX-License-Identifier: GPL-2.0-or-later
// A popup that belongs to the taskbar, such as the start menu or the calendar.
#pragma once
#include <QWidget>

class QPropertyAnimation;

// The window is transparent and covers the whole area above the taskbar, so that a click next to the
// popup can close it. Wayland gives a panel no other way to notice such a click.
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
    void mousePressEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool event(QEvent *) override;

private:
    QWidget *m_content;
    Corner m_corner;
    int m_anchor = 0;
    bool m_open = false;
    qint64 m_closedAt = 0;
    QPropertyAnimation *m_slide;
};
