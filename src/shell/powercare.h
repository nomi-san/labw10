// SPDX-License-Identifier: GPL-2.0-or-later
// As in Windows, the computer has one power mode for battery and one for when it is plugged in. The service only knows the present one.
#pragma once
#include <QObject>

class PowerCare : public QObject
{
    Q_OBJECT
public:
    explicit PowerCare(QObject *parent);

private:
    void modes();
    int m_source = -1; // 1: battery, 0: plugged in, -1: not known yet
};
