// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/scroll.h"

#include <QDateTime>
#include <QImage>
#include <QObject>
#include <QTimer>
#include <QVariantAnimation>
#include <QVariantMap>
#include <QWidget>
#include <functional>
#include <utility>

struct Note {
    uint id = 0;
    QString app, icon, title, body, desktopEntry;
    QImage image;
    QByteArray picture; // a large one above the text, packed. It is as wide as it shall appear, in pixels of the finest screen.
    std::function<void()> click; // of a message from the shell itself. It stays in the Action Center then.
    QStringList actions; // id, text, id, text, ...
    QDateTime time;
    int urgency = 1;
    bool transient = false;
};

// org.freedesktop.Notifications: other programs send their messages here.
class Notifications : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    static Notifications *instance();
    bool start();

    const QList<Note> &notes() const { return m_notes; } // newest first
    const Note *find(uint id) const;
    enum Reason { Expired = 1, Dismissed = 2, Closed = 3 };
    void remove(uint id, Reason reason);
    void clear();
    void invoke(uint id, const QString &action); // also removes it
    QIcon iconOf(const Note &n) const;
    uint post(Note note, int timeout = 5000); // also for messages from the shell itself. If it has the id of another one, it takes its place.
    void setPicture(uint id, const QByteArray &picture);

public Q_SLOTS:
    Q_SCRIPTABLE QStringList GetCapabilities() const;
    Q_SCRIPTABLE uint Notify(const QString &app_name, uint replaces_id, const QString &app_icon, const QString &summary, const QString &body,
                             const QStringList &actions, const QVariantMap &hints, int expire_timeout);
    Q_SCRIPTABLE void CloseNotification(uint id) { remove(id, Closed); }
    Q_SCRIPTABLE QString GetServerInformation(QString &vendor, QString &version, QString &spec_version) const;

Q_SIGNALS:
    Q_SCRIPTABLE void NotificationClosed(uint id, uint reason);
    Q_SCRIPTABLE void ActionInvoked(uint id, const QString &action_key);
    void arrived(uint id, int timeout);
    void removed(uint id);
    void opened(uint id); // by a click, and it stays
    void changed();

private:
    QList<Note> m_notes;
    uint m_next = 1;
};

// The messages that appear beside the clock. A new one slides in from the side of the screen. The window ends there, so that nothing of
// it is to be seen on the next screen. It is as high as there is room, but only the messages take the mouse. If it became smaller with
// each message that goes, a pointer that rests there would click at the wrong place, because labwc does not tell it.
class Toasts : public QWidget
{
    Q_OBJECT
public:
    explicit Toasts(QObject *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void hideEvent(QHideEvent *) override { m_mouse = {-1, -1}; }

private:
    struct Item { uint id; int left; QRect rect; };
    using Hit = std::pair<uint, QString>; // a message and what a click does: an action, or nothing if it is on the cross
    Hit at(const QPoint &pos) const;
    void refresh();
    void drop(uint id);
    QList<Item> m_items;
    QTimer m_tick;
    QPoint m_mouse{-1, -1};
    Hit m_pressed;
    QVariantAnimation m_slide; // how much of the way is still ahead, from 1 to 0
    uint m_new = 0; // the message that slides in
    bool m_first = false; // it begins with the next picture
};

// The Action Center: everything that was not dismissed
class ActionCenter : public QWidget
{
    Q_OBJECT
public:
    ActionCenter();
    QSize sizeHint() const override { return {396, 4000}; } // as tall as the screen allows

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void leaveEvent(QEvent *) override { m_mouse = {-1, -1}; restOnThumb(); }
    void resizeEvent(QResizeEvent *) override { m_height = -1; } // the list has another height
    void hideEvent(QHideEvent *) override { m_drag = false; m_tile = -1; m_mouse = {-1, -1}; restOnThumb(); }

private:
    struct Hit { QRect rect; uint id; QString action; bool close; QString group; };
    struct Tile { QString symbol, name; bool enabled, on; std::function<void()> click, more; }; // more: with the right button
    void fillTiles(); // with what this computer has
    QRect tileRect(qsizetype i) const;
    int tileAt(const QPoint &pos) const;
    QRect clearLink() const;
    int bottom() const; // where the tiles begin, or the brightness slider
    void restOnThumb(); // when the pointer does that for a while, the slider tells its value
    bool m_drag = false, m_tell = false;
    QTimer m_rest;
    QList<Tile> m_tiles;
    int m_tile = -1; // on which the button was pressed
    QStringList m_expanded; // programs that show all of their messages
    QList<Hit> m_hits;
    QPoint m_mouse{-1, -1};
    int m_height = 0;
    OverlayBar *m_bar = new OverlayBar(OverlayBar::dark, this);
};
