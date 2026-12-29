// SPDX-License-Identifier: GPL-2.0-or-later
#include "sun.h"

#include <QFile>
#include <QtMath>

static QByteArrayList linesOf(const char *name)
{
    QFile f(QStringLiteral("/usr/share/zoneinfo/") + QLatin1StringView(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll().split('\n') : QByteArrayList();
}

// "+1045" and "-07400", or with seconds: "+404251" and "-0740023"
static double degrees(const QByteArray &text, int whole)
{
    const double d = text.mid(1, whole).toInt() + text.mid(1 + whole, 2).toInt() / 60.0 + text.mid(3 + whole, 2).toInt() / 3600.0;
    return text.startsWith('-') ? -d : d;
}

static std::optional<Sun::Place> find(const QByteArray &zone)
{
    for (const QByteArray &line : linesOf("zone.tab")) // country, place, name
        if (const auto f = line.split('\t'); f.size() > 2 && f[2] == zone && !line.startsWith('#')) {
            const qsizetype second = qMax(f[1].lastIndexOf('+'), f[1].lastIndexOf('-'));
            return Sun::Place{degrees(f[1].left(second), 2), degrees(f[1].mid(second), 3)};
        }
    return {};
}

std::optional<Sun::Place> Sun::placeOf(const QByteArray &zone)
{
    if (const auto p = find(zone))
        return p;
    for (const QByteArray &line : linesOf("tzdata.zi")) // former names: "L Asia/Ho_Chi_Minh Asia/Saigon"
        if (const auto f = line.split(' '); f.size() == 3 && f[0] == "L" && f[2] == zone)
            return find(f[1]);
    return {};
}

// The formulas of the Astronomical Almanac for its position, exact to about a hundredth of a degree
bool Sun::isUp(const Place &place, qint64 when)
{
    const double days = double(when) / 86400 - 10957.5; // since noon of 1 January 2000
    const double anomaly = qDegreesToRadians(357.528 + 0.9856003 * days);
    const double longitude = qDegreesToRadians(280.460 + 0.9856474 * days + 1.915 * qSin(anomaly) + 0.020 * qSin(2 * anomaly));
    const double tilt = qDegreesToRadians(23.439 - 0.0000004 * days);
    const double ascension = qAtan2(qCos(tilt) * qSin(longitude), qCos(longitude)), declination = qAsin(qSin(tilt) * qSin(longitude));
    const double hour = qDegreesToRadians(280.46061837 + 360.98564736629 * days + place.longitude) - ascension, latitude = qDegreesToRadians(place.latitude);
    const double height = qRadiansToDegrees(qAsin(qSin(latitude) * qSin(declination) + qCos(latitude) * qCos(declination) * qCos(hour)));
    return height > -0.833; // its upper edge shows, and the air bends its light
}

// Looks every ten minutes, and then for the exact second
static QDateTime search(const Sun::Place &place, const QDateTime &from, int way)
{
    static constexpr int step = 600;
    const qint64 start = from.toSecsSinceEpoch();
    const bool now = Sun::isUp(place, start);
    for (int after = step; after <= 25 * 3600; after += step) {
        if (Sun::isUp(place, start + way * after) == now)
            continue;
        int before = after - step;
        while (after - before > 1) {
            const int middle = (before + after) / 2;
            (Sun::isUp(place, start + way * middle) == now ? before : after) = middle;
        }
        return QDateTime::fromSecsSinceEpoch(start + way * (way > 0 ? after : before));
    }
    return {};
}
QDateTime Sun::next(const Place &place, const QDateTime &from) { return search(place, from, 1); }
QDateTime Sun::last(const Place &place, const QDateTime &from) { return search(place, from, -1); }
