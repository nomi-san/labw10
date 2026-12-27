// SPDX-License-Identifier: GPL-2.0-or-later
// Remembers where every icon of the desktop stands, and finds a place for new ones.
#pragma once
#include <QHash>
#include <QPoint>
#include <QSize>
#include <QString>

class DeskPlaces
{
public:
    // One screen with the number of icons that fit there
    struct Room { QString screen; QSize cells; };
    struct Spot {
        int room = -1; // if all screens are full
        QPoint cell; // counted from the upper left corner
        bool operator==(const Spot &) const = default;
    };

    void load(const QString &file);
    bool save(); // if something is new
    bool isFresh() const { return m_fresh; }

    // The spots of these icons, in the same order. The first room is the main screen. An icon whose screen is gone, or whose place
    // is too far out now, stands somewhere else for that time and still keeps its place.
    // "complete": those that are not among them are gone for good. "close": without gaps, and new ones come last.
    QList<Spot> arrange(const QStringList &icons, const QList<Room> &rooms, bool complete = true, bool close = false);
    void put(const QString &icon, const Spot &spot, const QList<Room> &rooms);
    bool knows(const QString &icon) const { return m_places.contains(icon); }
    void sort(const QStringList &icons, const QList<Room> &rooms); // puts them in this order, each on the screen where it stands
    void rename(const QString &from, const QString &to);
    void settle() { m_settled = true; } // Until then new icons get no lasting place. Screens still change while the desktop starts.

private:
    QList<Spot> flow(const QStringList &icons, const QList<Room> &rooms);
    struct Place {
        QString screen; // empty: the main one, whichever that is
        QPoint cell;
        bool operator==(const Place &) const = default;
    };
    QHash<QString, Place> m_places, m_gone; // gone: of files that are no longer there. Some programs save a file by making it anew.
    QString m_file;
    bool m_fresh = false, m_settled = false;
};
