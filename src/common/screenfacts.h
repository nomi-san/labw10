// SPDX-License-Identifier: GPL-2.0-or-later
// What a monitor and the driver of its graphics card say about a screen. labwc passes only a part of it on.
#pragma once
#include "outputs.h"

struct ScreenFacts {
    QString name; // such as "DELL U2720Q". Screens of laptops often have only the type of their panel.
    int year = 0; // in which it was made
    QString plug; // such as "HDMI"
    QSize signal; // the size of the picture that goes through the cable
    int depth = 0; // bits for each of the three colours
    QString format; // of the colours, if it is certain
    bool hdr = false;
    int varies = -1; // whether it can show pictures at a variable rate, -1 if nobody says so
    QString card; // the folder of its graphics card, such as /sys/class/drm/card1/device

    explicit ScreenFacts(const ScreenInfo &screen);
    explicit ScreenFacts(const QByteArray &edid) { read(edid); } // for tests

private:
    void read(const QByteArray &edid); // the description of itself that a monitor sends
    void ask(const QString &card, quint32 connector);
};

namespace Labw10 {
// Whether the display hardware can change the colours of this screen, or of any one that is connected. The answer of labwc
// is no help, because the driver of VMware accepts other colours and never shows them.
bool canTint(const QString &screen = {});
}
