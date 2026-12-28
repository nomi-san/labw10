// SPDX-License-Identifier: GPL-2.0-or-later
// The icons on the desktop of all screens: where they are, which ones are chosen, and what the mouse and the keys do with them.
#pragma once
#include "deskgrid.h"
#include "deskplaces.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QSet>
#include <QTimer>
#include <optional>

class DeskActions;
class DeskDrag;
class DeskView;
class QKeyEvent;
class QWindow;
class RenameField;
class Thumbnails;

class DesktopIcons : public QObject
{
    Q_OBJECT
public:
    static DesktopIcons *instance();

    void add(DeskView *view);
    void remove(DeskView *view);
    void arrange(); // the icons, the screens or the taskbar have changed
    void applySettings();
    static bool isDesktop(const QWindow *w);

    int size() const { return m_size; } // of the icons
    void setSize(int size);
    void changeSize(bool larger) { setSize(DeskGrid::next(m_size, larger)); }
    bool isShown() const { return m_shown; }
    void setShown(bool on);
    bool isAutoArranged() const { return m_auto; } // without gaps
    void setAutoArranged(bool on);
    bool isAligned() const { return m_align; } // to the grid
    void setAligned(bool on);
    enum Order { Name, Size, Type, Date };
    void sortBy(Order order); // The same one again turns it round.
    Thumbnails *thumbnails() const { return m_thumbnails; }
    void repaint(const QSet<QString> &keys);

    // How an icon looks now
    bool isChosen(const QString &key) const; // not while the focus is elsewhere, also in the field for a name
    bool isCurrent(const QString &key) const { return m_active && m_current == key; }
    bool isHot(const QString &key) const { return m_hot == key; }
    bool withKeys() const { return m_keys; } // the current one gets a dotted line
    bool isRenamed(const QString &key) const; // The field for its name is open.
    bool isCut(const QString &key) const; // It waits on the clipboard for its new place.
    QRect frame() const { return m_frame; }  // that the mouse draws
    QString current() const { return m_current; }
    QStringList chosen() const; // as they stand, column by column

    void rename(const QString &key); // opens the field for its name
    void welcome(const QString &key, const QPoint &at); // A new file goes to the place next to the pointer, and gets the field for its name.
    // Another program brings files, which may take a while. Until it says that they have arrived, all new ones go to this place, one
    // below the other. Without a place they fill the first gaps. In the end they are chosen, if the user has not done anything else.
    void expect(const QPoint &at, bool dropped = false); // dropped: between others, if there are no gaps
    void arrived(const QByteArrayList &names);

    // Dragging. All places are in the coordinates of all screens.
    DeskDrag *drag() const { return m_drag; }
    QString iconAt(const QPoint &p) const;
    DeskView *viewAt(const QPoint &p) const;
    DeskView *viewOf(const QString &key) const;
    void shift(const QStringList &keys, const QPoint &from, const QPoint &to); // They keep their places to each other.
    void gather(const QStringList &keys, const QPoint &at); // one below the other
    std::optional<QPointF> gap(const DeskView *view) const { return m_gap && m_gap->first == view ? std::optional(m_gap->second) : std::nullopt; } // the cell below the line
    void showGap(); // or not

    // From the views. All places are in the coordinates of all screens.
    void press(const QPoint &at, Qt::MouseButton button, Qt::KeyboardModifiers keys);
    void move(const QPoint &at, Qt::MouseButtons buttons, Qt::KeyboardModifiers keys);
    void release(const QPoint &at, Qt::MouseButton button);
    void doubleClick(const QPoint &at, Qt::MouseButton button);
    void leave();
    bool key(QKeyEvent *e);
    void contextMenu(DeskView *view, const QPoint &at);
    QString noteAt(const QPoint &at) const; // what is shown when the pointer rests there

private:
    DesktopIcons();
    QList<DeskView *> viewsInOrder() const; // the one of the main screen first
    static QList<DeskPlaces::Room> roomsOf(const QList<DeskView *> &views);
    QPointF middleOf(const QString &key) const;
    using Gap = std::pair<const DeskView *, QPointF>;
    std::optional<Gap> gapAt(const QPoint &p) const;
    void put(const QList<std::pair<QString, QPointF>> &corners, const QPoint &pointer);
    void choose(const QSet<QString> &keys);
    void setCurrent(const QString &key);
    void setHot(const QString &key);
    void setFrame(const QRect &r);
    void drawFrame(const QPoint &to, Qt::KeyboardModifiers keys);
    void setActive(bool on);
    QSet<QString> between(const QString &a, const QString &b) const;
    QString nextOne(int key) const;
    QString typed(const QString &letters);
    QStringList inOrder() const; // as they stand, column by column
    void land(const QStringList &keys);

    QList<DeskView *> m_views;
    DeskPlaces m_places;
    DeskActions *m_actions;
    DeskDrag *m_drag;
    Thumbnails *m_thumbnails;
    QTimer m_save, m_saveSize, m_renameSoon;
    int m_size = 48;
    bool m_shown = true, m_auto = false, m_align = true, m_shadow = true;
    int m_order = -1;
    bool m_turned = false;
    QString m_font;

    QSet<QString> m_chosen, m_before; // before: when the frame was begun
    QString m_current, m_anchor, m_hot, m_pressed;
    enum { Nothing, OnlyThis, LeaveOut } m_onRelease = Nothing;
    bool m_active = false, m_keys = false, m_framing = false, m_onName = false;
    QElapsedTimer m_activeFor;
    QPoint m_from; // of the frame, or of the click
    QRect m_frame;
    QPointer<RenameField> m_field;
    QString m_renamed, m_awaited; // awaited: a new file that has not been read yet
    std::optional<QPoint> m_landing; // where new files go
    std::optional<QPointF> m_first; // the place that the first of them got
    bool m_between = false; // whether they go between the others
    std::optional<Gap> m_gap;
    QSet<QString> m_arrived, m_brought; // arrived: have not been read yet. brought: are there and were chosen
    bool m_choose = false; // those that arrive
    QString m_typed;
    QElapsedTimer m_typedAt;
};
