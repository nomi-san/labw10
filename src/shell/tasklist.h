// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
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
    QList<TaskButton *> m_buttons;
};
