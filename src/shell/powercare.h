// SPDX-License-Identifier: GPL-2.0-or-later
// As in Windows, the computer has one power mode for battery and one for when it is plugged in. The service only knows the present one.
// Here is also everything that battery saver does, apart from what others see for themselves in the settings: nothing moves (Effects),
// and there are no new pictures for the desktop.
#pragma once
#include <QObject>

class PowerCare : public QObject
{
    Q_OBJECT
public:
    explicit PowerCare(QObject *parent);

private:
    void refresh();
    void modes();
    void saver();
    static void dim(bool on);
    void warn();
    int m_source = -1; // 1: battery, 0: plugged in, -1: not known yet
    int m_warned = 0; // how often since the last charge
    uint m_message = 0;
};
