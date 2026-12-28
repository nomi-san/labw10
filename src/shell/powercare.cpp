// SPDX-License-Identifier: GPL-2.0-or-later
#include "powercare.h"
#include "common/battery.h"
#include "common/data.h"
#include "common/powermode.h"

#include <QSettings>

PowerCare::PowerCare(QObject *parent) : QObject(parent)
{
    connect(Battery::instance(), &Battery::changed, this, &PowerCare::modes);
    connect(PowerMode::instance(), &PowerMode::changed, this, &PowerCare::modes);
    modes();
}

// Another source of power brings its own mode. Otherwise the mode was chosen, here or by another program, and is noted down.
void PowerCare::modes()
{
    PowerMode *mode = PowerMode::instance();
    if (mode->all().isEmpty() || !Battery::instance()->known())
        return;
    QSettings &cfg = Labw10::settings();
    const int source = Battery::instance()->onBattery(), before = std::exchange(m_source, source);
    const QString key = source ? QStringLiteral("power/modeOnBattery") : QStringLiteral("power/mode"), noted = cfg.value(key).toString();
    if (before != source && (before >= 0 || !noted.isEmpty())) // the first time ever, the computer keeps the mode that it has
        mode->set(PowerMode::fromKey(noted));
    if (mode->isBorrowed() || noted == PowerMode::key(mode->now()))
        return;
    cfg.setValue(key, PowerMode::key(mode->now()));
    cfg.sync();
}
