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
    BarButton(int width, QWidget *parent);
    void setChecked(bool on) { m_checked = on; update(); }

Q_SIGNALS:
    void clicked();
    void menuRequested(int x);

protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override { m_hover = true; update(); }
    void leaveEvent(QEvent *) override { m_hover = m_down = false; update(); }
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    bool event(QEvent *) override;
    virtual void paintContent(QPainter &p) = 0;

    bool m_hover = false, m_down = false, m_checked = false;
};

// One screen has the main taskbar. The taskbars of other screens leave out the search box, the tray,
// the Action Center and the strip that shows the desktop.
class Taskbar : public QWidget
{
    Q_OBJECT
public:
    Taskbar(QScreen *screen, bool main);
    QScreen *barScreen() const { return m_screen; }
    bool isMain() const { return m_main; }
    void applySettings();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    void contextMenu(int x);
    void place();

    QPointer<QScreen> m_screen;
    const bool m_main;
    BarButton *m_start, *m_clock, *m_action, *m_peek, *m_searchIcon;
    QWidget *m_search, *m_tray = nullptr;
    class TaskList *m_tasks;
};
