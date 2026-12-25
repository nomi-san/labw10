// SPDX-License-Identifier: GPL-2.0-only
#include "bluetooth.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <linux/rfkill.h>

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

static const auto bluez = QStringLiteral("org.bluez"), adapterInterface = QStringLiteral("org.bluez.Adapter1"),
                  properties = QStringLiteral("org.freedesktop.DBus.Properties"), manager = QStringLiteral("org.freedesktop.DBus.ObjectManager");

Bluetooth *Bluetooth::instance()
{
    static auto *b = new Bluetooth;
    return b;
}

Bluetooth::Bluetooth()
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    QDBusConnection bus = QDBusConnection::systemBus();
    auto *w = new QDBusServiceWatcher(bluez, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(w, &QDBusServiceWatcher::serviceOwnerChanged, this, &Bluetooth::refresh);
    bus.connect(bluez, QString(), properties, QStringLiteral("PropertiesChanged"), this, SLOT(propertiesChanged(QString,QVariantMap,QStringList)));
    // adapters that are plugged in or removed
    bus.connect(bluez, QStringLiteral("/"), manager, QStringLiteral("InterfacesAdded"), this, SLOT(refresh()));
    bus.connect(bluez, QStringLiteral("/"), manager, QStringLiteral("InterfacesRemoved"), this, SLOT(refresh()));
    refresh();
}

void Bluetooth::set(const QString &adapter, bool powered)
{
    if (std::exchange(m_adapter, adapter) != adapter || std::exchange(m_powered, powered) != powered) {
        m_powered = powered;
        Q_EMIT changed();
    }
}

void Bluetooth::refresh()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(bluez)) // asking would start the service
        return set({}, false);
    const QDBusMessage m = QDBusMessage::createMethodCall(bluez, QStringLiteral("/"), manager, QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<Objects> reply = *w;
        if (reply.isError())
            return set({}, false);
        const Objects objects = reply.value();
        for (auto it = objects.cbegin(); it != objects.cend(); ++it)
            if (const auto a = it->constFind(adapterInterface); a != it->cend())
                return set(it.key().path(), a->value(QStringLiteral("Powered")).toBool());
        set({}, false);
    });
}

void Bluetooth::propertiesChanged(const QString &interface, const QVariantMap &values, const QStringList &)
{
    if (interface == adapterInterface && values.contains(QStringLiteral("Powered")))
        refresh(); // there can be several adapters
}

void Bluetooth::setEnabled(bool on)
{
    if (!available())
        return;
    // An adapter that was switched off with a key or by airplane mode refuses to start until that is undone.
    if (QFile f(QStringLiteral("/dev/rfkill")); on && f.open(QIODevice::WriteOnly | QIODevice::Unbuffered)) {
        rfkill_event e = {};
        e.op = RFKILL_OP_CHANGE_ALL;
        e.type = RFKILL_TYPE_BLUETOOTH;
        f.write(reinterpret_cast<const char *>(&e), RFKILL_EVENT_SIZE_V1);
    }
    QDBusMessage m = QDBusMessage::createMethodCall(bluez, m_adapter, properties, QStringLiteral("Set"));
    m << adapterInterface << QStringLiteral("Powered") << QVariant::fromValue(QDBusVariant(on));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (w->isError())
            qWarning("Bluetooth: %s", qPrintable(w->error().message()));
        refresh();
    });
}
