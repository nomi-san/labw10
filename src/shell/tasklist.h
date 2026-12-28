// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPointer>
#include <QTimer>
#include <QWidget>

class Toplevel;
struct App;

// One taskbar button: a pinned program, a running one, or both.
class TaskButton : public QWidget
{
    Q_OBJECT
public:
    TaskButton(const QString &key, QWidget *parent);

    QString key;    // desktop file id, or the app id of a window that has none
    bool pinned = false;
    QList<Toplevel *> windows;

    const App *app() const;
    QString name() const;
    QIcon icon() const;

    void appear(); // the icon of a program that has just started
    void refresh(); // after a change of the windows

protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;

private:
    void click();
    void jumpList();
    int middle() const; // its place on the taskbar
    bool m_hover = false, m_down = false, m_wasActive = false;
    QTimer m_rest;

    // What moves: the highlight of the active program, the line below it, the light below the pointer, and the icon. Each goes from
    // 0 to 1 or back. The clock only exists meanwhile.
    enum Part { Highlight, Line, Light, Icon, Parts };
    struct Motion { qreal from = 0, to = 0; int start = 0, length = 0; };
    class Clock;
    void turn(Part part, bool on, int length);
    bool isMoving(const Motion &m) const;
    qreal progress(Part part) const;
    Motion m_motions[Parts];
    QPointer<Clock> m_clock;
};

class TaskList : public QWidget
{
    Q_OBJECT
public:
    TaskList(bool main, QWidget *parent);

    static QStringList pinned();
    static bool isPinned(const QString &id) { return pinned().contains(id, Qt::CaseInsensitive); }
    static void setPinned(const QString &id, bool on);

    void rebuild();

protected:
    void resizeEvent(QResizeEvent *) override;
    void moveEvent(QMoveEvent *) override;
    void showEvent(QShowEvent *) override;

private:
    void place();
    void tellPlaces();
    const bool m_main;
    bool m_built = false;
    QList<TaskButton *> m_buttons;
};
