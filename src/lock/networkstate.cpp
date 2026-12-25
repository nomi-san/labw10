// SPDX-License-Identifier: GPL-2.0-or-later
#include "networkstate.h"
#include "common/data.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QTimer>
#include <functional>

static const auto nm = QStringLiteral("org.freedesktop.NetworkManager");
static const auto root = QStringLiteral("/org/freedesktop/NetworkManager");
static const auto properties = QStringLiteral("org.freedesktop.DBus.Properties");

static void get(QObject *context, const QString &path, const QString &interface, const char *name, const std::function<void(const QVariant &)> &then)
{
    QDBusMessage m = QDBusMessage::createMethodCall(nm, path, properties, QStringLiteral("Get"));
    m << interface << QLatin1StringView(name).toString();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), context);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, context, [w, then] {
        w->deleteLater();
        const QDBusPendingReply<QDBusVariant> r = *w;
        then(r.isError() ? QVariant() : r.value().variant());
    });
}

NetworkState::NetworkState()
{
    QDBusConnection::systemBus().connect(nm, root, properties, QStringLiteral("PropertiesChanged"), this, SLOT(refresh()));
    auto *t = new QTimer(this); // the strength of Wi-Fi
    connect(t, &QTimer::timeout, this, &NetworkState::refresh);
    t->start(15000);
    refresh();
}

void NetworkState::refresh()
{
    get(this, root, nm, "PrimaryConnectionType", [this](const QVariant &type) {
        if (type.toString() != u"802-11-wireless")
            return set(!type.isValid() ? Unknown : type.toString().isEmpty() ? Offline : Cable);
        get(this, root, nm, "PrimaryConnection", [this](const QVariant &connection) {
            get(this, connection.value<QDBusObjectPath>().path(), nm + QStringLiteral(".Connection.Active"), "SpecificObject", [this](const QVariant &point) {
                get(this, point.value<QDBusObjectPath>().path(), nm + QStringLiteral(".AccessPoint"), "Strength",
                    [this](const QVariant &strength) { set(Wifi, Labw10::wifiBars(strength.toInt())); });
            });
        });
    });
}

void NetworkState::set(Kind kind, int bars)
{
    if (kind == m_kind && bars == m_bars)
        return;
    m_kind = kind;
    m_bars = bars;
    Q_EMIT changed();
}
