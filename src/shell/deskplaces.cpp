// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskplaces.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRect>
#include <QSaveFile>
#include <QSet>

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
            m_places.insert(it.key(), {a[0].toString(), QPoint(a[1].toInt(), a[2].toInt())});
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

QList<DeskPlaces::Spot> DeskPlaces::arrange(const QStringList &icons, const QList<Room> &rooms, bool complete, bool close)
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
    if (close)
        return flow(icons, rooms);

    QSet<std::pair<int, QPoint>> taken;
    QList<qsizetype> homeless, fresh;
    const auto fits = [&](const Spot &s) { return QRect(QPoint(), rooms[s.room].cells).contains(s.cell) && !taken.contains({s.room, s.cell}); };
    const auto give = [&](qsizetype i, const Spot &s) {
        spots[i] = s;
        taken.insert({s.room, s.cell});
    };
    for (qsizetype i = 0; i < icons.size(); ++i) {
        const auto known = m_places.constFind(icons[i]);
        if (known == m_places.cend()) {
            fresh << i;
            continue;
        }
        const Spot s{roomNamed(known->screen, rooms), known->cell};
        // On another screen than its own it is a guest, and those who live there come first.
        const bool home = known->screen.isEmpty() || rooms[s.room].screen == known->screen;
        if (home && fits(s))
            give(i, s);
        else
            homeless << i;
    }
    // Those without their place go as near to it as possible, first on the same screen.
    for (qsizetype i : std::as_const(homeless)) {
        const Place &p = m_places[icons[i]];
        const int own = roomNamed(p.screen, rooms);
        Spot best;
        int way = INT_MAX;
        for (int n = 0; n < rooms.size() && best.room < 0; ++n) {
            const int r = n == 0 ? own : n <= own ? n - 1 : n;
            for (int x = 0; x < rooms[r].cells.width(); ++x)
                for (int y = 0; y < rooms[r].cells.height(); ++y) {
                    const QPoint d = QPoint(x, y) - p.cell;
                    if (const int far = d.x() * d.x() + d.y() * d.y(); far < way && fits({r, {x, y}})) {
                        way = far;
                        best = {r, {x, y}};
                    }
                }
        }
        if (best.room >= 0)
            give(i, best);
    }
    // New ones fill the first gaps from the top left, column by column.
    for (qsizetype i : std::as_const(fresh)) {
        Spot s;
        for (int r = 0; r < rooms.size() && s.room < 0; ++r)
            for (int x = 0; x < rooms[r].cells.width() && s.room < 0; ++x)
                for (int y = 0; y < rooms[r].cells.height() && s.room < 0; ++y)
                    if (fits({r, {x, y}}))
                        s = {r, {x, y}};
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
    QList<std::tuple<int, int, int, int, qsizetype>> order; // room, kind, column, row, and which one
    for (qsizetype i = 0; i < icons.size(); ++i) {
        const auto known = m_places.constFind(icons[i]);
        const int r = known == m_places.cend() ? 0 : roomNamed(known->screen, rooms);
        const int kind = known == m_places.cend() ? New : known->screen.isEmpty() || rooms[r].screen == known->screen ? Lives : Guest;
        order.append({r, kind, kind == New ? 0 : known->cell.x(), kind == New ? 0 : known->cell.y(), i});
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
            spots[i] = {to, {used[to] / rooms[to].cells.height(), used[to] % rooms[to].cells.height()}};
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
            put(icons[i], {r, {used[r] / rooms[r].cells.height(), used[r] % rooms[r].cells.height()}}, rooms);
            ++used[r];
        }
}

void DeskPlaces::put(const QString &icon, const Spot &spot, const QList<Room> &rooms)
{
    const Place p{spot.room ? rooms[spot.room].screen : QString(), spot.cell};
    if (m_places.value(icon, {QStringLiteral("?"), {}}) == p)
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
