// SPDX-License-Identifier: GPL-2.0-or-later
#include "battery.h"
#include "data.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QSettings>

static const auto upower = QStringLiteral("org.freedesktop.UPower");
static const auto computer = QStringLiteral("/org/freedesktop/UPower");
static const auto device = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
static const auto properties = QStringLiteral("org.freedesktop.DBus.Properties");

Battery *Battery::instance()
{
    static auto *b = new Battery;
    return b;
}

Battery::Battery()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    for (const QString &path : {computer, device})
        bus.connect(upower, path, properties, QStringLiteral("PropertiesChanged"), this, SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
    auto *w = new QDBusServiceWatcher(upower, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(w, &QDBusServiceWatcher::serviceOwnerChanged, this, &Battery::refresh);
    refresh();
}

void Battery::refresh()
{
    ask(computer, upower, &Battery::takeComputer);
    ask(device, QStringLiteral("org.freedesktop.UPower.Device"), &Battery::takeBattery);
}

void Battery::ask(const QString &path, const QString &interface, void (Battery::*take)(const QVariantMap &))
{
    QDBusMessage m = QDBusMessage::createMethodCall(upower, path, properties, QStringLiteral("GetAll"));
    m << interface;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, take] {
        const QDBusPendingReply<QVariantMap> r = *w;
        w->deleteLater();
        (this->*take)(r.isError() ? QVariantMap() : r.value());
    });
}

void Battery::takeBattery(const QVariantMap &v)
{
    m_present = v.value(QStringLiteral("IsPresent")).toBool() && v.value(QStringLiteral("Type")).toUInt() == 2;
    m_percent = qRound(v.value(QStringLiteral("Percentage")).toDouble());
    m_state = v.value(QStringLiteral("State")).toInt();
    m_toEmpty = v.value(QStringLiteral("TimeToEmpty")).toLongLong();
    m_toFull = v.value(QStringLiteral("TimeToFull")).toLongLong();
    m_known = true; // both, because the answers come in the order of the questions
    Q_EMIT changed();
}

static bool below(int percent) { return percent <= Labw10::settings().value(QStringLiteral("power/saverAt"), 20).toInt(); }

bool Battery::saving() const
{
    const QString said = Labw10::settings().value(QStringLiteral("power/saver")).toString();
    return onBattery() && said != u"off" && (said == u"on" || below(m_percent));
}

void Battery::setSaving(bool on)
{
    Labw10::settings().setValue(QStringLiteral("power/saver"), on == below(m_percent) ? QStringLiteral("auto") : on ? QStringLiteral("on") : QStringLiteral("off"));
    Labw10::settings().sync();
    Q_EMIT changed();
}

static QString tenth(const char *name, int percent) { return QLatin1StringView(name) + QString::number(qBound(0, (percent + 5) / 10, 10)); }
QString Battery::symbol() const { return tenth(saving() ? "battery-saver-" : onBattery() ? "battery-" : "battery-charging-", m_percent); }

static QString inWords(qint64 seconds)
{
    const qint64 h = seconds / 3600, m = seconds % 3600 / 60;
    const QString minutes = m == 1 ? QObject::tr("1 minute") : QObject::tr("%1 minutes").arg(m), hours = h == 1 ? QObject::tr("1 hour") : QObject::tr("%1 hours").arg(h);
    return !h ? minutes : m ? hours + u' ' + minutes : hours;
}

static QString inShort(qint64 seconds)
{
    const qint64 h = seconds / 3600, m = seconds % 3600 / 60;
    return h ? QObject::tr("%1 hr %2 min").arg(h).arg(m, 2, 10, QLatin1Char('0')) : QObject::tr("%1 min").arg(m);
}

QString Battery::time() const
{
    if (onBattery())
        return m_toEmpty >= 60 ? tr("%1\nremaining").arg(inWords(m_toEmpty)) : QString();
    if (m_state == 4)
        return tr("Fully charged");
    return m_state == 1 && m_toFull >= 60 ? tr("%1\nuntil fully charged").arg(inWords(m_toFull)) : tr("Plugged in");
}

QString Battery::summary() const
{
    if (onBattery())
        return (m_toEmpty >= 60 ? tr("%1 (%2%) remaining").arg(inShort(m_toEmpty)).arg(m_percent) : tr("%1% remaining").arg(m_percent))
            + (saving() ? u'\n' + tr("Battery saver on") : QString());
    if (m_state == 4)
        return tr("Fully charged (%1%)").arg(m_percent);
    return m_state == 1 && m_toFull >= 60 ? tr("%1 to full charge").arg(inShort(m_toFull)) : tr("%1% available (plugged in)").arg(m_percent);
}
