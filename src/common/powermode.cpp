// SPDX-License-Identifier: GPL-2.0-or-later
#include "powermode.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

static const auto service = QStringLiteral("net.hadess.PowerProfiles"), path = QStringLiteral("/net/hadess/PowerProfiles");
static const auto properties = QStringLiteral("org.freedesktop.DBus.Properties");
static const QString keys[] = {QStringLiteral("power-saver"), QStringLiteral("balanced"), QStringLiteral("performance")}; // in the order of the modes

PowerMode *PowerMode::instance()
{
    static auto *p = new PowerMode;
    return p;
}

PowerMode::PowerMode()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(service, path, properties, QStringLiteral("PropertiesChanged"), this, SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
    auto *w = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(w, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        m_receipt = 0; // a new one does not know about it
        if (m_saving && !now.isEmpty())
            hold();
        refresh();
    });
    refresh();
}

QString PowerMode::key(Mode mode) { return keys[mode]; }

PowerMode::Mode PowerMode::fromKey(const QString &key)
{
    for (const Mode m : {BetterBattery, BestPerformance})
        if (keys[m] == key)
            return m;
    return BetterPerformance;
}

void PowerMode::refresh()
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, properties, QStringLiteral("GetAll"));
    m << service;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        const QDBusPendingReply<QVariantMap> r = *w;
        w->deleteLater();
        if (m_setting) // this may still be from before
            return;
        const QVariantMap v = r.isError() ? QVariantMap() : r.value();
        QStringList names;
        for (const QVariantMap &one : qdbus_cast<QList<QVariantMap>>(v.value(QStringLiteral("Profiles")).value<QDBusArgument>()))
            names << one.value(QStringLiteral("Profile")).toString();
        QList<Mode> all;
        for (const Mode mode : {BetterBattery, BetterPerformance, BestPerformance})
            if (names.contains(keys[mode]))
                all << mode;
        const Mode now = fromKey(v.value(QStringLiteral("ActiveProfile")).toString());
        const bool borrowed = !qdbus_cast<QList<QVariantMap>>(v.value(QStringLiteral("ActiveProfileHolds")).value<QDBusArgument>()).isEmpty();
        if ((std::exchange(m_all, all) != all) | (std::exchange(m_now, now) != now) | (std::exchange(m_borrowed, borrowed) != borrowed))
            Q_EMIT changed();
    });
}

void PowerMode::set(Mode mode)
{
    if (!m_all.contains(mode) || (mode == m_now && !m_borrowed))
        return;
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, properties, QStringLiteral("Set"));
    m << service << QStringLiteral("ActiveProfile") << QVariant::fromValue(QDBusVariant(keys[mode]));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    ++m_setting;
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        if (w->isError())
            qWarning("Power mode: %s", qPrintable(w->error().message()));
        w->deleteLater();
        if (!--m_setting)
            refresh();
    });
    if (std::exchange(m_now, mode) != mode)
        Q_EMIT changed();
}

void PowerMode::borrow(bool on)
{
    if (std::exchange(m_saving, on) == on)
        return;
    if (on)
        return hold();
    if (const uint receipt = std::exchange(m_receipt, 0)) {
        QDBusMessage m = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("ReleaseProfile"));
        QDBusConnection::systemBus().asyncCall(m << receipt); // which fails if another mode was chosen meanwhile
    }
}

// The service takes it back by itself if this program ends.
void PowerMode::hold()
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("HoldProfile"));
    m << keys[BetterBattery] << tr("Battery saver") << QStringLiteral("labw10");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<uint> r = *w;
        if (r.isError())
            return;
        m_receipt = r.value();
        if (!m_saving) { // it is over already
            m_saving = true;
            borrow(false);
        }
    });
}
