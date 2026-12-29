// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/nightlight.h"

#include <functional>

class QObject;

// Calls back now and whenever the night light was switched or its settings changed, by somebody or by the schedule.
void followNightLight(QObject *page, std::function<void(const NightLight::Plan &plan, bool on, const QDateTime &until)> show);
QString timeText(const QDateTime &time); // as on the taskbar
