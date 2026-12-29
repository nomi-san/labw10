// SPDX-License-Identifier: GPL-2.0-or-later
// When the night light is on. The shell and the login screen follow this, and the Settings app shows it.
#pragma once
#include "sun.h"

#include <array>

namespace NightLight {

struct Plan {
    bool on = false; // switched by hand ...
    QDateTime since; // ... at this time. The schedule takes over again at its next change.
    bool scheduled = false;
    std::optional<Sun::Place> place; // from sunset to sunrise there, or without a place at these hours
    QTime from{21, 0}, to{7, 0};
    int strength = 48; // 0 to 100
};

bool available(); // whether the display hardware can do it. Virtual computers cannot.
std::optional<Sun::Place> here();

Plan plan(); // from the settings file
bool isOn(const Plan &plan, const QDateTime &now);
QDateTime nextSwitch(const Plan &plan, const QDateTime &now); // none if it stays as it is
std::pair<QDateTime, QDateTime> night(const Sun::Place &place, const QDateTime &now); // this one, or by day the next one

void setOn(bool on); // by hand
void setSchedule(bool on, bool sunset, QTime from, QTime to); // applies at once

// How much of red, green and blue is left, 0 to 1
std::array<double, 3> color(double strength);

} // namespace NightLight
