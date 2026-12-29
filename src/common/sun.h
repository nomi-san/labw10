// SPDX-License-Identifier: GPL-2.0-or-later
// When the sun rises and sets, without the internet: calculated for the city that the time zone is named after.
#pragma once
#include <QDateTime>
#include <optional>

namespace Sun {

struct Place {
    double latitude, longitude;
};
std::optional<Place> placeOf(const QByteArray &timeZone); // some have no city, such as UTC

bool isUp(const Place &place, qint64 when); // in seconds since 1970
// The next sunrise or sunset after this time, or the last one before it. None if the sun stays up or down all day.
QDateTime next(const Place &place, const QDateTime &from);
QDateTime last(const Place &place, const QDateTime &from);

} // namespace Sun
