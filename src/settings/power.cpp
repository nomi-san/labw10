// SPDX-License-Identifier: GPL-2.0-or-later
// After how long the screen goes off and the computer sleeps, and how much power it may use
#include "common/battery.h"
#include "common/powermode.h"
#include "common/powerslider.h"
#include "page.h"
#include "pages.h"
#include "store.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QtMath>
#include <algorithm>

namespace {

class PowerPage : public Page
{
    Q_OBJECT
public:
    PowerPage()
    {
        heading(tr("Screen"), 1);
        m_onBattery << times(tr("On battery power, turn off after"), QStringLiteral("power/screenOffOnBattery"), 20);
        m_pluggedIn << times(tr("When plugged in, turn off after"), QStringLiteral("power/screenOff"), 28);
        m_sleep << heading(tr("Sleep"), 47);
        m_onBattery << times(tr("On battery power, PC goes to sleep after"), QStringLiteral("power/sleepOnBattery"), 20);
        m_pluggedIn << times(tr("When plugged in, PC goes to sleep after"), QStringLiteral("power/sleep"), 28);
        m_sleep << m_onBattery.last() << m_pluggedIn.last();
        auto *slider = new PowerSlider(false);
        m_modes << heading(tr("Performance and Energy"), 70) << add(slider, 38);
        connect(Store::instance(), &Store::changed, slider, &PowerSlider::refresh); // battery saver

        connect(Battery::instance(), &Battery::changed, this, &PowerPage::refresh);
        connect(PowerMode::instance(), &PowerMode::changed, this, &PowerPage::refresh);
        refresh();
        // Some computers cannot sleep.
        const auto login = QStringLiteral("org.freedesktop.login1");
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(QDBusMessage::createMethodCall(
            login, QStringLiteral("/org/freedesktop/login1"), login + QStringLiteral(".Manager"), QStringLiteral("CanSuspend"))), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            const QDBusPendingReply<QString> r = *w;
            m_canSleep = r.isValid() && r.value() != u"no" && r.value() != u"na";
            refresh();
        });
    }

private:
    // The usual times in minutes, and the one that is set if it is another one. 0 is never.
    static QList<int> minutes(const QString &key)
    {
        QList<int> all{1, 2, 3, 5, 10, 15, 20, 25, 30, 45, 60, 120, 180, 240, 300, 0};
        if (const int now = qCeil(Store::get(key).toDouble()); now > 0 && !all.contains(now))
            all.insert(std::lower_bound(all.begin(), all.end() - 1, now), now);
        return all;
    }

    static QString name(int minutes)
    {
        const int hours = minutes / 60;
        if (!minutes)
            return tr("Never");
        if (minutes % 60)
            return minutes == 1 ? tr("1 minute") : tr("%1 minutes").arg(minutes);
        return hours == 1 ? tr("1 hour") : tr("%1 hours").arg(hours);
    }

    Combo *times(const QString &title, const QString &key, int above)
    {
        auto *list = add(new Combo(title, 180), above);
        const auto show = [list, key] {
            const QList<int> all = minutes(key);
            QStringList names;
            for (int m : all)
                names << name(m);
            list->setItems(names, int(all.indexOf(qCeil(Store::get(key).toDouble()))));
        };
        connect(list, &Combo::chosen, this, [key](int i) { Store::set(key, minutes(key).value(i)); });
        connect(Store::instance(), &Store::changed, list, show);
        show();
        return list;
    }

    void refresh()
    {
        const bool battery = Battery::instance()->present();
        for (QWidget *w : std::as_const(m_onBattery))
            w->setVisible(battery && (m_canSleep || !m_sleep.contains(w)));
        for (QWidget *w : std::as_const(m_pluggedIn)) {
            w->setVisible(m_canSleep || !m_sleep.contains(w));
            setAbove(w, battery ? 28 : 20);
        }
        m_sleep.first()->setVisible(m_canSleep);
        for (QWidget *w : std::as_const(m_modes))
            w->setVisible(PowerSlider::isUseful());
    }

    QList<QWidget *> m_onBattery, m_pluggedIn, m_sleep, m_modes;
    bool m_canSleep = true;
};
} // namespace

Page *newPowerPage() { return new PowerPage; }

#include "power.moc"
