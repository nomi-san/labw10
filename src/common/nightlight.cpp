// SPDX-License-Identifier: GPL-2.0-or-later
#include "nightlight.h"
#include "data.h"
#include "screenfacts.h"

#include <QSettings>
#include <QTimeZone>
#include <cmath>

bool NightLight::available() { return Labw10::canTint(); }
std::optional<Sun::Place> NightLight::here() { return Sun::placeOf(QTimeZone::systemTimeZoneId()); }

NightLight::Plan NightLight::plan()
{
    const QSettings &s = Labw10::settings();
    const auto time = [&s](const char *key, QTime fallback) {
        const QTime t = QTime::fromString(s.value(QLatin1StringView(key)).toString(), QStringLiteral("H:mm"));
        return t.isValid() ? t : fallback;
    };
    Plan p;
    p.on = s.value(QStringLiteral("nightlight/on"), p.on).toBool();
    p.since = QDateTime::fromString(s.value(QStringLiteral("nightlight/since")).toString(), Qt::ISODate);
    p.scheduled = s.value(QStringLiteral("nightlight/scheduled"), p.scheduled).toBool();
    if (p.scheduled && s.value(QStringLiteral("nightlight/sunset"), true).toBool())
        p.place = here();
    p.from = time("nightlight/from", p.from);
    p.to = time("nightlight/to", p.to);
    p.strength = qBound(0, s.value(QStringLiteral("nightlight/strength"), p.strength).toInt(), 100);
    return p;
}

// Whether the schedule wants it on, and when it changes its mind for the next time or did so for the last time
static bool wanted(const NightLight::Plan &p, const QDateTime &now)
{
    if (p.place)
        return !Sun::isUp(*p.place, now.toSecsSinceEpoch());
    const QTime t = now.time();
    return p.from < p.to ? t >= p.from && t < p.to : p.from > p.to && (t >= p.from || t < p.to);
}

static QDateTime nextChange(const NightLight::Plan &p, const QDateTime &now)
{
    if (p.place)
        return Sun::next(*p.place, now);
    const auto next = [&now](QTime t) { const QDateTime d(now.date(), t); return d > now ? d : QDateTime(now.date().addDays(1), t); };
    return p.from == p.to ? QDateTime() : qMin(next(p.from), next(p.to));
}

static QDateTime lastChange(const NightLight::Plan &p, const QDateTime &now)
{
    if (p.place)
        return Sun::last(*p.place, now);
    const auto last = [&now](QTime t) { const QDateTime d(now.date(), t); return d <= now ? d : QDateTime(now.date().addDays(-1), t); };
    return p.from == p.to ? QDateTime() : qMax(last(p.from), last(p.to));
}

bool NightLight::isOn(const Plan &p, const QDateTime &now)
{
    if (!p.scheduled)
        return p.on;
    if (p.since.isValid() && p.since <= now)
        if (const QDateTime last = lastChange(p, now); !last.isValid() || p.since >= last)
            return p.on;
    return wanted(p, now);
}

QDateTime NightLight::nextSwitch(const Plan &p, const QDateTime &now)
{
    if (!p.scheduled)
        return {};
    QDateTime next = nextChange(p, now);
    if (next.isValid() && wanted(p, next) == isOn(p, now)) // switched by hand to what comes next anyway
        next = nextChange(p, next);
    return next;
}

std::pair<QDateTime, QDateTime> NightLight::night(const Sun::Place &place, const QDateTime &now)
{
    const QDateTime next = Sun::next(place, now);
    if (!next.isValid())
        return {};
    return Sun::isUp(place, now.toSecsSinceEpoch()) ? std::pair(next, Sun::next(place, next)) : std::pair(Sun::last(place, now), next);
}

void NightLight::setOn(bool on)
{
    QSettings &s = Labw10::settings();
    s.setValue(QStringLiteral("nightlight/on"), on);
    s.setValue(QStringLiteral("nightlight/since"), QDateTime::currentDateTime().toString(Qt::ISODate));
    s.sync();
}

void NightLight::setSchedule(bool on, bool sunset, QTime from, QTime to)
{
    QSettings &s = Labw10::settings();
    if (!on) // it stays as it is now
        s.setValue(QStringLiteral("nightlight/on"), isOn(plan(), QDateTime::currentDateTime()));
    s.remove(QStringLiteral("nightlight/since"));
    s.setValue(QStringLiteral("nightlight/scheduled"), on);
    s.setValue(QStringLiteral("nightlight/sunset"), sunset);
    s.setValue(QStringLiteral("nightlight/from"), from.toString(QStringLiteral("H:mm")));
    s.setValue(QStringLiteral("nightlight/to"), to.toString(QStringLiteral("H:mm")));
    s.sync();
}

std::array<double, 3> NightLight::color(double strength)
{
    // Windows goes from 6500 K, the usual white, to 1200 K. The colour of each temperature follows Tanner Helland's approximation.
    const double t = (6500 - 53 * strength) / 100;
    const auto green = [](double t) { return 99.4708025861 * std::log(t) - 161.1195681661; };
    const auto blue = [](double t) { return t <= 19 ? 0 : 138.5177312231 * std::log(t - 10) - 305.0447927307; };
    return {1, qBound(0.0, green(t) / green(65), 1.0), qBound(0.0, blue(t) / blue(65), 1.0)};
}
