// SPDX-License-Identifier: GPL-2.0-or-later
// Remembers where every icon of the desktop stands, and finds a place for new ones.
#pragma once
#include <QHash>
#include <QPointF>
#include <QSize>
#include <QSizeF>
#include <QString>

class DeskPlaces
{
public:
    // One screen with the number of icons that fit there
    struct Room {
        QString screen;
        QSize cells;
        QSizeF rest = {0, 0}; // beside and below them, in parts of a cell. Icons that are not aligned can use it.
        QPointF last() const { return {cells.width() - 1 + rest.width(), cells.height() - 1 + rest.height()}; }
        bool contains(const QPointF &cell) const { return cell.x() >= 0 && cell.y() >= 0 && cell.x() <= last().x() && cell.y() <= last().y(); }
    };
    struct Spot {
        int room = -1; // if all screens are full
        QPointF cell; // counted from the upper left corner, and whole if the icon is aligned to the grid
        bool operator==(const Spot &) const = default;
    };
    enum Way { Aligned, Free, Close }; // to the grid, anywhere, or without gaps

    void load(const QString &file);
    bool save(); // if something is new
    bool isFresh() const { return m_fresh; }

    // The spots of these icons, in the same order. The first room is the main screen. An icon whose screen is gone, or whose place
    // is too far out now, stands somewhere else for that time and still keeps its place.
    // "complete": those that are not among them are gone for good. Without gaps, new ones come last.
    QList<Spot> arrange(const QStringList &icons, const QList<Room> &rooms, bool complete = true, Way way = Aligned);
    void put(const QString &icon, const Spot &spot, const QList<Room> &rooms);
    bool knows(const QString &icon) const { return m_places.contains(icon); }
    void sort(const QStringList &icons, const QList<Room> &rooms); // puts them in this order, each on the screen where it stands
    void rename(const QString &from, const QString &to);
    void settle() { m_settled = true; } // Until then new icons get no lasting place. Screens still change while the desktop starts.
    static bool overlap(const QPointF &a, const QPointF &b); // icons at these places of a screen
    // The free place that is nearest to this one, or the place itself if they are all full. "taken": where the others are.
    static QPointF nearest(const QPointF &wanted, const Room &room, const QList<QPointF> &taken, bool aligned);

private:
    QList<Spot> flow(const QStringList &icons, const QList<Room> &rooms);
    struct Place {
        QString screen; // empty: the main one, whichever that is
        QPointF cell;
        bool operator==(const Place &) const = default;
    };
    QHash<QString, Place> m_places, m_gone; // gone: of files that are no longer there. Some programs save a file by making it anew.
    QString m_file;
    bool m_fresh = false, m_settled = false;
};
