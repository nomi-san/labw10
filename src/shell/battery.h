// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/battery.h"

#include <QWidget>

class BatteryPanel : public QWidget
{
    Q_OBJECT
public:
    BatteryPanel();
    QSize sizeHint() const override { return {360, 112}; }

protected:
    void paintEvent(QPaintEvent *) override;
};
