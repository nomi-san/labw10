// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWidget>

// A flat taskbar button with the Windows 10 hover and press colours.
class BarButton : public QWidget
{
    Q_OBJECT
public:
    BarButton(int along, QWidget *parent); // its size along the edge of the screen
    void setChecked(bool on) { m_checked = on; update(); }

Q_SIGNALS:
    void clicked();
    void menuRequested(const QPoint &pointer);

protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override { m_hover = true; update(); }
    void leaveEvent(QEvent *) override { m_hover = m_down = false; update(); }
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    bool event(QEvent *) override;
    virtual void paintContent(QPainter &p) = 0;

    bool m_hover = false, m_down = false, m_checked = false;
    int m_gap = 0; // the part at the far end that belongs to the button but never lights up
    int m_open = 0x0d, m_openHover = 0x26; // how much white it gets while its popup is open
};

// One screen has the main taskbar. The taskbars of other screens leave out the search box, the tray,
// the Action Center and the strip that shows the desktop.
// Look::dock tells where it is and how large. When that changes, the taskbars are made anew.
class Taskbar : public QWidget
{
    Q_OBJECT
public:
    Taskbar(QScreen *screen, bool main);
    bool isMain() const { return m_main; }
    bool hasSearchBox() const { return !m_search->isHidden(); }
    int searchBoxStart() const; // its place along the edge

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void applySettings();
    void contextMenu(const QPoint &pointer);
    void askForKeyboard();
    void place();
    void slide(bool in);
    bool inUse() const;

    QPointer<QScreen> m_screen;
    const bool m_main;
    QWidget *m_strip; // holds everything. It moves out of the window while the taskbar hides itself.
    class QPropertyAnimation *m_slide = nullptr;
    QTimer m_watch;
    bool m_in = true, m_entered = false, m_dragged = false;
    BarButton *m_start, *m_clock, *m_action, *m_peek, *m_searchIcon;
    QWidget *m_search, *m_tray = nullptr;
    class TaskList *m_tasks;
};
