// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/battery.h"
#include "common/powerslider.h"

#include <QWidget>

class BatteryPanel : public QWidget
{
    Q_OBJECT
public:
    BatteryPanel();
    QSize sizeHint() const override { return {360, link().bottom() + 16}; }

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    void refresh();
    QRect link() const; // to the settings
    PowerSlider *m_slider = new PowerSlider(true, this);
    bool m_hot = false; // the link
};
