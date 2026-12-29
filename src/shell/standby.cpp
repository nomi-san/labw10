// SPDX-License-Identifier: GPL-2.0-or-later
#include "standby.h"
#include "audio.h"
#include "common/battery.h"
#include "common/data.h"
#include "power.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QGuiApplication>
#include <QSettings>

static const auto login = QStringLiteral("org.freedesktop.login1"), manager = QStringLiteral("org.freedesktop.login1.Manager"), path = QStringLiteral("/org/freedesktop/login1");

Standby::Standby(QObject *parent) : QObject(parent), m_awake(this)
{
    connect(&m_screens, &Idle::began, this, [this] { light(false); });
    connect(&m_screens, &Idle::ended, this, [this] { light(true); });
    connect(&m_computer, &Idle::began, this, &Standby::sleep);
    connect(&m_awake, &Awake::changed, this, [this] { refresh(); });
    connect(&m_awake, &Awake::touched, this, [this] { refresh(true); });
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this] { if (m_dark) refresh(true); }); // a new one is lit from the start
    connect(Battery::instance(), &Battery::changed, this, [this] { refresh(); });
    QDBusConnection::systemBus().connect(login, path, manager, QStringLiteral("PrepareForSleep"), this, SLOT(sleeping(bool)));
    m_again.setSingleShot(true);
    m_again.setInterval(60000);
    connect(&m_again, &QTimer::timeout, this, &Standby::sleep);
    Idle::lightScreens(true); // a shell that crashed while they were dark cannot do it any more
    refresh();
}

void Standby::refresh(bool anew)
{
    const auto time = [](const QString &key) {
        return qint64(60000 * Labw10::settings().value(Battery::instance()->onBattery() ? key + QStringLiteral("OnBattery") : key).toDouble());
    };
    const qint64 screens = m_awake.screen() ? 0 : time(QStringLiteral("power/screenOff")), computer = m_awake.computer() ? 0 : time(QStringLiteral("power/sleep"));
    if ((std::exchange(m_screensAfter, screens) != screens) | anew) {
        light(true);
        m_screens.setTime(screens);
    }
    if ((std::exchange(m_computerAfter, computer) != computer) | anew)
        m_computer.setTime(computer);
}

void Standby::light(bool on)
{
    if (std::exchange(m_dark, !on) == on)
        Idle::lightScreens(on);
}

// Music goes on, and so does what other programs have told logind about, such as the installation of updates.
void Standby::sleep()
{
    if (!m_computer.isIdle())
        return;
    if (Audio::instance()->isPlaying())
        return m_again.start();
    QDBusMessage m = QDBusMessage::createMethodCall(login, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << manager << QStringLiteral("BlockInhibited");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QDBusVariant> r = *w;
        const QStringList held = r.isError() ? QStringList() : r.value().variant().toString().split(u':');
        if (held.contains(u"sleep") || held.contains(u"idle"))
            m_again.start();
        else if (m_computer.isIdle())
            Power::sleepUnasked();
    });
}
