// SPDX-License-Identifier: GPL-2.0-or-later
// Checks when the night light is on: with set hours, over midnight, after switching by hand, and from sunset to sunrise.
#include "common/nightlight.h"

#include <QTimeZone>
#include <cstdio>

using namespace NightLight;

static int failed = 0;
static QDateTime at(int day, int h, int m = 0) { return {QDate(2026, 12, day), QTime(h, m)}; }
static void check(const char *what, const Plan &p, const QDateTime &now, bool on, const QDateTime &next)
{
    if (isOn(p, now) == on && nextSwitch(p, now) == next)
        return;
    ++failed;
    std::printf("FAILED %s: %s until %s, expected %s until %s\n", what, isOn(p, now) ? "on" : "off", qPrintable(nextSwitch(p, now).toString(Qt::ISODate)), on ? "on" : "off", qPrintable(next.toString(Qt::ISODate)));
}

// Compares with the times that almanacs give, in the time of the place, to three minutes.
static void sun(const char *zone, const QDate &day, const char *rise, const char *set)
{
    const QTimeZone z(zone);
    const auto place = Sun::placeOf(zone);
    if (!place) {
        ++failed;
        std::printf("FAILED %s: no place\n", zone);
        return;
    }
    const QDateTime noon = QDateTime(day, QTime(12, 30), z);
    const auto time = [&z](const QDateTime &t) { return t.isValid() ? t.toTimeZone(z).time() : QTime(); };
    const QTime isRise = time(Sun::last(*place, noon)), isSet = time(Sun::next(*place, noon));
    const auto close = [](QTime is, const char *should) {
        const QTime t = QTime::fromString(QLatin1StringView(should), QStringLiteral("H:mm"));
        return is.isValid() == t.isValid() && (!t.isValid() || qAbs(is.secsTo(t.addSecs(30))) <= 180);
    };
    if (close(isRise, rise) && close(isSet, set))
        return;
    ++failed;
    std::printf("FAILED %s on %s: %s to %s, expected %s to %s\n", zone, qPrintable(day.toString(Qt::ISODate)), qPrintable(isRise.toString()), qPrintable(isSet.toString()), rise, set);
}

int main()
{
    Plan p;
    check("never used", p, at(10, 23), false, {});
    p.on = true;
    check("switched on by hand", p, at(10, 12), true, {});
    p = {};
    p.scheduled = true; // 21:00 to 7:00
    check("before the evening", p, at(10, 20, 59), false, at(10, 21));
    check("in the evening", p, at(10, 21), true, at(11, 7));
    check("after midnight", p, at(11, 6, 59), true, at(11, 7));
    check("in the morning", p, at(11, 7), false, at(11, 21));
    p.on = false, p.since = at(10, 22);
    check("switched off in the evening", p, at(10, 22, 1), false, at(11, 21));
    check("still off after midnight", p, at(11, 3), false, at(11, 21));
    check("on again the next evening", p, at(11, 21, 5), true, at(12, 7));
    p.on = true, p.since = at(10, 15);
    check("switched on in the afternoon", p, at(10, 16), true, at(11, 7));
    check("stays on in the evening", p, at(10, 22), true, at(11, 7));
    check("off the next morning", p, at(11, 8), false, at(11, 21));
    p.since = at(20, 12); // the clock was set back since then
    check("switched in the future", p, at(11, 8), false, at(11, 21));
    p = {};
    p.scheduled = true, p.from = QTime(1, 0), p.to = QTime(5, 0);
    check("hours within a day, before", p, at(10, 0, 30), false, at(10, 1));
    check("hours within a day, inside", p, at(10, 3), true, at(10, 5));
    check("hours within a day, after", p, at(10, 12), false, at(11, 1));
    p.to = p.from;
    check("no time in between", p, at(10, 3), false, {});

    sun("Asia/Ho_Chi_Minh", {2026, 12, 29}, "6:10", "17:39");
    sun("Asia/Saigon", {2026, 6, 21}, "5:33", "18:18"); // its former name
    sun("Europe/London", {2026, 6, 21}, "4:43", "21:21");
    sun("Europe/London", {2026, 12, 21}, "8:04", "15:53");
    sun("America/New_York", {2026, 12, 21}, "7:16", "16:31");
    sun("Australia/Sydney", {2026, 12, 21}, "5:41", "20:05");
    sun("Atlantic/Reykjavik", {2026, 12, 21}, "11:22", "15:30");
    sun("Arctic/Longyearbyen", {2026, 12, 21}, "", ""); // no day
    sun("Arctic/Longyearbyen", {2026, 6, 21}, "", ""); // no night
    if (Sun::placeOf("Etc/UTC") || Sun::placeOf("Nowhere") || Sun::placeOf({})) {
        ++failed;
        std::printf("FAILED a place for UTC\n");
    }
    p = {};
    p.scheduled = true;
    p.place = Sun::placeOf("Arctic/Longyearbyen");
    check("polar night", p, at(21, 12), true, {});
    p.on = false, p.since = at(21, 11);
    check("switched off in the polar night", p, at(21, 12), false, {});
    p.since = {};
    p.place = Sun::placeOf(QTimeZone::systemTimeZoneId());
    if (p.place) { // whatever it is: at every moment the next switch is the first one, and it changes something
        for (int h = 0; h < 24 * 14; ++h) {
            const QDateTime now = at(1, 0, 7).addSecs(h * 3600), next = nextSwitch(p, now);
            const bool on = isOn(p, now);
            const auto [from, to] = night(*p.place, now);
            if (!next.isValid() || isOn(p, next) == on || isOn(p, next.addSecs(-1)) != on || from >= to || (on ? to : from) != next || (on && from > now)) {
                ++failed;
                std::printf("FAILED at %s: %d until %s, night from %s to %s\n", qPrintable(now.toString()), on, qPrintable(next.toString()), qPrintable(from.toString()), qPrintable(to.toString()));
                break;
            }
        }
    }

    double before[3] = {1, 1, 1};
    for (int s = 0; s <= 100; ++s) {
        const auto c = color(s);
        const bool good = c[0] == 1 && c[1] <= before[1] && c[2] <= before[2] && c[1] >= c[2] && c[2] >= 0 && (s || (c[1] == 1 && c[2] == 1));
        if (!good) {
            ++failed;
            std::printf("FAILED colour at %d: %.2f %.2f %.2f\n", s, c[0], c[1], c[2]);
        }
        std::copy(c.begin(), c.end(), before);
    }
    std::printf("%d failed. Here the night is from %s to %s, colours at 48: %.2f %.2f, at 100: %.2f %.2f, this computer %s\n", failed,
                qPrintable(p.place ? night(*p.place, QDateTime::currentDateTime()).first.toString(QStringLiteral("H:mm:ss")) : QString()),
                qPrintable(p.place ? night(*p.place, QDateTime::currentDateTime()).second.toString(QStringLiteral("H:mm:ss")) : QString()),
                color(48)[1], color(48)[2], color(100)[1], color(100)[2], available() ? "can do it" : "cannot do it");
    return failed;
}
