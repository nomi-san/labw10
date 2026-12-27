// SPDX-License-Identifier: GPL-2.0-or-later
// Tells when the clock was set, such as by the network after the start. The kernel says the same when the computer wakes up.
#pragma once
#include <QObject>

class ClockWatch : public QObject
{
    Q_OBJECT
public:
    static ClockWatch *instance();

Q_SIGNALS:
    void set();

private:
    ClockWatch();
};
