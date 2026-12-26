// SPDX-License-Identifier: GPL-2.0-or-later
// What the kernel knows about a Wi-Fi connection
#pragma once
#include <QString>

struct WiFi {
    QString network;   // its name
    QString standard;  // such as "802.11ax"
    int signal = -1;   // percent
    double speed = 0;  // bits per second
};
WiFi readWiFi(int interfaceIndex);
