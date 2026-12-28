// SPDX-License-Identifier: GPL-2.0-or-later
#include "powercare.h"
#include "common/backlight.h"
#include "common/battery.h"
#include "common/data.h"
#include "common/powermode.h"
#include "notifications.h"
#include "shell.h"

#include <QSettings>

PowerCare::PowerCare(QObject *parent) : QObject(parent)
{
    connect(Battery::instance(), &Battery::changed, this, &PowerCare::refresh);
    connect(PowerMode::instance(), &PowerMode::changed, this, &PowerCare::refresh);
    connect(Notifications::instance(), &Notifications::ActionInvoked, this, [this](uint id) {
        if (id == m_message)
            Shell::instance()->openSettings(QStringLiteral("battery"));
    });
    refresh();
}

void PowerCare::refresh()
{
    if (!Battery::instance()->known())
        return;
    modes();
    saver();
    warn();
}

// Another source of power brings its own mode. Otherwise the mode was chosen, here or by another program, and is noted down.
void PowerCare::modes()
{
    PowerMode *mode = PowerMode::instance();
    if (mode->all().isEmpty())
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

void PowerCare::saver()
{
    const Battery *b = Battery::instance();
    QSettings &cfg = Labw10::settings();
    const bool on = b->saving();
    if (m_source >= 0) // or else the mode for this source, which is set first, would end it
        PowerMode::instance()->borrow(on);
    dim(on && cfg.value(QStringLiteral("power/saverDims"), true).toBool());
    if (!b->onBattery() && cfg.value(QStringLiteral("power/saver")).toString() != u"auto") // the charge that the user's word counted until
        cfg.setValue(QStringLiteral("power/saver"), QStringLiteral("auto"));
    if (cfg.value(QStringLiteral("power/saving")).toBool() != on)
        cfg.setValue(QStringLiteral("power/saving"), on);
    cfg.sync();
}

// Darker by 30%. Both values are noted down, so that the brightness also comes back if the computer was switched off meanwhile, and
// not if the user has changed it.
void PowerCare::dim(bool on)
{
    const auto key = QStringLiteral("power/dimmed");
    Backlight *light = Backlight::instance();
    QSettings &cfg = Labw10::settings();
    const QStringList noted = cfg.value(key).toString().split(u'>');
    if (!light->available() || on == (noted.size() == 2))
        return;
    light->refresh();
    if (on) {
        const int before = light->percent();
        light->setPercent(qRound(before * 0.7));
        cfg.setValue(key, QStringLiteral("%1>%2").arg(before).arg(light->percent()));
    } else {
        if (light->percent() == noted[1].toInt())
            light->setPercent(noted[0].toInt());
        cfg.setValue(key, QString());
    }
}

// Once when the battery is low, and once more when it is very low.
void PowerCare::warn()
{
    const Battery *b = Battery::instance();
    auto *notes = Notifications::instance();
    if (!b->onBattery()) {
        if (std::exchange(m_warned, 0))
            notes->CloseNotification(m_message);
        return;
    }
    const int level = b->veryLow() ? 2 : b->low() ? 1 : 0;
    if (level <= m_warned)
        return;
    m_warned = level;
    const QImage picture = Labw10::symbol(b->symbol(), 48, Qt::white, 2).toImage();
    m_message = notes->Notify(tr("Battery"), m_message, {}, level == 2 ? tr("Your battery is very low") : tr("Your battery is running low."),
                              level == 2 ? tr("Plug in your PC now.") : tr("You might want to plug in your PC."), {QStringLiteral("default"), QString()},
                              {{QStringLiteral("image-data"), picture}, {QStringLiteral("urgency"), level}}, 0);
}
