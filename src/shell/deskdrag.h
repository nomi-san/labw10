// SPDX-License-Identifier: GPL-2.0-or-later
// Dragging the icons of the desktop, and what happens to everything that is dropped there. Where icons stand is the business of
// DesktopIcons.
#pragma once
#include "common/runnable.h"
#include "common/webdrop.h"
#include "deskactions.h"

#include <QByteArrayList>
#include <QHash>
#include <QObject>
#include <QPoint>
#include <QStringList>
#include <QTimer>

class DragPicture;
class QDropEvent;

class DeskDrag : public QObject
{
    Q_OBJECT
public:
    explicit DeskDrag(QObject *parent);

    // Drags these icons, and comes back when they are dropped or the user has thought better of it.
    void begin(const QStringList &keys, const QPoint &from, Qt::MouseButton button);

    // From the views. All places are in the coordinates of all screens.
    void enter(QDropEvent *e, const QPoint &at);
    void over(QDropEvent *e, const QPoint &at);
    void leave();
    void drop(QDropEvent *e, const QPoint &at);

    QString target() const { return m_action == Nothing ? QString() : m_it.target.key; } // the icon that takes it
    bool isPlacing() const { return m_action != Nothing && m_it.target.kind == Target::Desktop; } // on the desktop itself, at pointer()
    QPoint pointer() const { return m_it.at; }

private:
    enum Action { Nothing, Place, Copy, Move, Link, ToBin, Open }; // place: only the icons move
    struct Target {
        enum Kind { Nowhere, Desktop, Folder, Bin, Program } kind = Nowhere;
        QString key, name;
        QByteArray folder;
    };
    struct Load {
        QStringList icons; // that are dragged from here
        QByteArrayList files; // the addresses of what is dragged
        WebDrop::Kind web = WebDrop::Nothing; // something from a browser instead
        bool ours = false; // from this desktop
        QPoint from, at;
        Target target;
        Runnable program;
    };
    Target targetAt(const QPoint &at);
    Action actionFor(const Target &t, Qt::KeyboardModifiers keys);
    bool isNear(const QByteArray &folder); // on the same drive as the files
    void set(const Target &target, Action action);
    void look(); // which keys are held, while the mouse stands still
    void say();
    static DeskActions::Goal goal(const Load &it);
    static void act(Action action, const Load &it);
    void ask(); // after the right button

    Load m_it;
    bool m_here = false, m_inside = false, m_dropped = false; // here: over the desktop. inside: they lie in its folder
    Qt::DropActions m_possible;
    Action m_action = Nothing;
    Qt::KeyboardModifiers m_keys;
    Qt::DropAction m_elsewhere = Qt::IgnoreAction; // what another program would do
    DragPicture *m_picture = nullptr;
    QTimer m_look;
    QHash<QString, Runnable> m_programs; // the icons that have been asked about it
    QHash<QByteArray, bool> m_near;
};
