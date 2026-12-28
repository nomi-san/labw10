// SPDX-License-Identifier: GPL-2.0-or-later
// Switches the screens off and lets the computer sleep when nobody uses it: Settings > System > Power & sleep
#pragma once
#include "awake.h"
#include "common/idle.h"

#include <QTimer>

class Standby : public QObject
{
    Q_OBJECT
public:
    explicit Standby(QObject *parent);
    void refresh(bool anew = false); // after a change. anew: counts from now on in any case

private Q_SLOTS:
    void sleeping(bool begins) { if (!begins) refresh(true); } // logind says so. Somebody has just woken the computer up.

private:
    void light(bool on);
    void sleep();
    Awake m_awake;
    Idle m_screens, m_computer;
    qint64 m_screensAfter = -1, m_computerAfter = -1; // in ms
    bool m_dark = false;
    QTimer m_again;
};
