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

QList<DeskPlaces::Spot> DeskPlaces::arrange(const QStringList &icons, const QList<Room> &rooms, bool complete)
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

    const auto roomOf = [&](const Place &p) {
        for (int r = 1; r < rooms.size(); ++r)
            if (rooms[r].screen == p.screen)
                return r;
        return 0;
    };
    QSet<std::pair<int, QPoint>> taken;
    QList<qsizetype> homeless, fresh;
    const auto fits = [&](const Spot &s) { return QRect(QPoint(), rooms[s.room].cells).contains(s.cell) && !taken.contains({s.room, s.cell}); };
    const auto give = [&](qsizetype i, const Spot &s) {
        spots[i] = s;
        taken.insert({s.room, s.cell});
    };
    for (qsizetype i = 0; i < icons.size(); ++i) {
        auto known = m_places.constFind(icons[i]);
        if (known == m_places.cend()) {
            const auto before = m_gone.constFind(icons[i]);
            if (before == m_gone.cend()) {
                fresh << i;
                continue;
            }
            known = m_places.insert(icons[i], *before);
            m_gone.erase(before);
            m_fresh = true;
        }
        const Spot s{roomOf(*known), known->cell};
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
        const int own = roomOf(p);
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
