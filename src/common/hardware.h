// SPDX-License-Identifier: GPL-2.0-or-later
// What udev knows about the devices of the computer, and the names of its graphics cards
#pragma once
#include <QHash>
#include <QString>
#include <functional>

class QObject;

namespace Hardware {

using Properties = QHash<QString, QString>;
void properties(QObject *parent, const QString &device, std::function<void(const Properties &)> then);

// Such as "AMD Radeon Vega Series". device is the folder of the card, such as /sys/class/drm/card1/device.
void cardName(QObject *parent, const QString &device, std::function<void(const QString &)> then);

} // namespace Hardware
