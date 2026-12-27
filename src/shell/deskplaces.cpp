// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskplaces.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QtMath>
#include <limits>

static const auto listName = QStringLiteral("places");

void DeskPlaces::load(const QString &file)
{
    m_file = file;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object().value(listName).toObject();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonArray a = it->toArray();
        if (a.size() == 3)
            m_places.insert(it.key(), {a[0].toString(), QPointF(a[1].toDouble(), a[2].toDouble())});
    }
}

bool DeskPlaces::save()
{
    if (!m_fresh || m_file.isEmpty())
        return false;
    QJsonObject all;
    for (auto it = m_places.cbegin(); it != m_places.cend(); ++it)
        all.insert(it.key(), QJsonArray{it->screen, it->cell.x(), it->cell.y()});
    QDir().mkpath(QFileInfo(m_file).path());
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(QJsonObject{{listName, all}}).toJson()) < 0 || !f.commit())
        return false;
    m_fresh = false;
    return true;
}

static int roomNamed(const QString &screen, const QList<DeskPlaces::Room> &rooms)
{
    for (int r = 1; r < rooms.size(); ++r)
        if (rooms[r].screen == screen)
            return r;
    return 0;
}

bool DeskPlaces::overlap(const QPointF &a, const QPointF &b) { return qAbs(a.x() - b.x()) < 0.999 && qAbs(a.y() - b.y()) < 0.999; }

static double farFrom(const QPointF &a, const QPointF &b) { return QPointF::dotProduct(a - b, a - b); }
static QPointF whole(const QPointF &cell) { return cell.toPoint(); }

QPointF DeskPlaces::nearest(const QPointF &wanted, const Room &room, const QList<QPointF> &taken, bool aligned)
{
    const auto free = [&](const QPointF &c) { return room.contains(c) && std::none_of(taken.cbegin(), taken.cend(), [&](const QPointF &t) { return overlap(c, t); }); };
    if (!aligned && free(wanted))
        return wanted;
    QPointF best = wanted;
    double least = std::numeric_limits<double>::max();
    for (int x = 0; x < room.cells.width(); ++x)
        for (int y = 0; y < room.cells.height(); ++y)
            if (const double far = farFrom(QPointF(x, y), wanted); far < least && free(QPointF(x, y))) {
                least = far;
                best = QPointF(x, y);
            }
    return best;
}

QList<DeskPlaces::Spot> DeskPlaces::arrange(const QStringList &icons, const QList<Room> &rooms, bool complete, Way way)
{
    QList<Spot> spots(icons.size());
    if (rooms.isEmpty())
        return spots;
    const QSet<QString> there(icons.begin(), icons.end());
    for (auto it = m_places.begin(); it != m_places.end();) {
        if (!complete || there.contains(it.key())) {
            ++it;
            continue;
        }
        m_gone.insert(it.key(), it.value());
        it = m_places.erase(it);
        m_fresh = true;
    }
    for (const QString &i : icons)
        if (const auto before = m_gone.constFind(i); before != m_gone.cend() && !m_places.contains(i)) {
            m_places.insert(i, *before);
            m_gone.erase(before);
            m_fresh = true;
        }
    if (way == Close)
        return flow(icons, rooms);

    QSet<std::pair<int, QPoint>> taken; // the cells that an icon touches: one if it is aligned, and up to four otherwise
    const auto touched = [](const QPointF &cell) {
        const int x = qFloor(cell.x() + 0.001), y = qFloor(cell.y() + 0.001), right = qCeil(cell.x() - 0.001), below = qCeil(cell.y() - 0.001);
        return QList<QPoint>{{x, y}, {right, y}, {x, below}, {right, below}};
    };
    const auto fits = [&](const Spot &s) {
        const QList<QPoint> cells = touched(s.cell);
        return rooms[s.room].contains(s.cell) && std::none_of(cells.cbegin(), cells.cend(), [&](const QPoint &c) { return taken.contains({s.room, c}); });
    };
    const auto give = [&](qsizetype i, const Spot &s) {
        spots[i] = s;
        for (const QPoint &c : touched(s.cell))
            taken.insert({s.room, c});
    };
    QList<std::tuple<bool, double, qsizetype>> homeless; // a guest or not, how far from a cell, and which one
    QList<qsizetype> fresh;
    for (qsizetype i = 0; i < icons.size(); ++i) {
        const auto known = m_places.constFind(icons[i]);
        if (known == m_places.cend()) {
            fresh << i;
            continue;
        }
        const Spot s{roomNamed(known->screen, rooms), known->cell};
        // On another screen than its own it is a guest, and those who live there come first.
        const bool home = known->screen.isEmpty() || rooms[s.room].screen == known->screen;
        const double off = farFrom(s.cell, whole(s.cell));
        if (home && (way == Free ? rooms[s.room].contains(s.cell) : off < 1e-6 && fits(s))) // Anywhere means also on top of each other.
            give(i, s);
        else
            homeless.append({!home, off, i});
    }
    // Those without their place go as near to it as possible, first on the same screen.
    std::sort(homeless.begin(), homeless.end());
    for (const auto &[guest, off, i] : std::as_const(homeless)) {
        const Place p = m_places[icons[i]];
        const int own = roomNamed(p.screen, rooms);
        Spot best;
        double least = std::numeric_limits<double>::max();
        if (way == Free && fits({own, p.cell}))
            best = {own, p.cell};
        for (int n = 0; n < rooms.size() && best.room < 0; ++n) {
            const int r = n == 0 ? own : n <= own ? n - 1 : n;
            for (int x = 0; x < rooms[r].cells.width(); ++x)
                for (int y = 0; y < rooms[r].cells.height(); ++y)
                    if (const double far = farFrom(QPointF(x, y), p.cell); far < least && fits({r, QPointF(x, y)})) {
                        least = far;
                        best = {r, QPointF(x, y)};
                    }
        }
        if (best.room < 0)
            continue;
        give(i, best);
        if (m_settled && way == Aligned && !guest && best.room == own && rooms[own].contains(p.cell)) // not only for the time of a smaller screen
            put(icons[i], best, rooms);
    }
    // New ones fill the first gaps from the top left, column by column.
    for (qsizetype i : std::as_const(fresh)) {
        Spot s;
        for (int r = 0; r < rooms.size() && s.room < 0; ++r)
            for (int x = 0; x < rooms[r].cells.width() && s.room < 0; ++x)
                for (int y = 0; y < rooms[r].cells.height() && s.room < 0; ++y)
                    if (fits({r, QPointF(x, y)}))
                        s = {r, QPointF(x, y)};
        if (s.room < 0)
            break;
        give(i, s);
        if (m_settled)
            put(icons[i], s, rooms);
    }
    return spots;
}

// In the order in which they stand. Behind those who live on a screen come the guests, and then the new ones.
QList<DeskPlaces::Spot> DeskPlaces::flow(const QStringList &icons, const QList<Room> &rooms)
{
    enum { Lives, Guest, New };
    QList<std::tuple<int, int, int, double, qsizetype>> order; // room, kind, column, row, and which one
    for (qsizetype i = 0; i < icons.size(); ++i) {
        const auto known = m_places.constFind(icons[i]);
        const int r = known == m_places.cend() ? 0 : roomNamed(known->screen, rooms);
        const int kind = known == m_places.cend() ? New : known->screen.isEmpty() || rooms[r].screen == known->screen ? Lives : Guest;
        order.append({r, kind, kind == New ? 0 : qRound(known->cell.x()), kind == New ? 0 : known->cell.y(), i});
    }
    std::sort(order.begin(), order.end());
    QList<Spot> spots(icons.size());
    QList<int> used(rooms.size());
    for (int full = 0; full < 2; ++full) // Those without room on their screen go to another one that still has some.
        for (const auto &[r, kind, x, y, i] : std::as_const(order)) {
            int to = r;
            const auto free = [&](int n) { return used[n] < rooms[n].cells.width() * rooms[n].cells.height(); };
            for (int n = 0; full && n < rooms.size() && !free(to); ++n)
                to = n;
            if (spots[i].room >= 0 || !free(to))
                continue;
            spots[i] = {to, QPointF(used[to] / rooms[to].cells.height(), used[to] % rooms[to].cells.height())};
            ++used[to];
            if (m_settled && kind != Guest && to == r)
                put(icons[i], spots[i], rooms);
        }
    return spots;
}

void DeskPlaces::sort(const QStringList &icons, const QList<Room> &rooms)
{
    const QList<Spot> now = arrange(icons, rooms, false);
    QList<int> used(rooms.size());
    for (qsizetype i = 0; i < icons.size(); ++i)
        if (const int r = now[i].room; r >= 0) {
            put(icons[i], {r, QPointF(used[r] / rooms[r].cells.height(), used[r] % rooms[r].cells.height())}, rooms);
            ++used[r];
        }
}

void DeskPlaces::put(const QString &icon, const Spot &spot, const QList<Room> &rooms)
{
    const Place p{spot.room ? rooms[spot.room].screen : QString(), spot.cell};
    if (const auto now = m_places.constFind(icon); now != m_places.cend() && *now == p)
        return;
    m_places.insert(icon, p);
    m_gone.remove(icon);
    m_fresh = true;
}

// The former name keeps the place too. Editors often put a file aside for a moment and write a new one in its stead.
void DeskPlaces::rename(const QString &from, const QString &to)
{
    const auto it = m_places.constFind(from);
    if (it == m_places.cend() || m_places.contains(to) || m_gone.contains(to))
        return;
    const Place p = *it;
    m_places.insert(to, p);
    m_fresh = true;
}
