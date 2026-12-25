// SPDX-License-Identifier: GPL-2.0-only
#include "battery.h"
#include "common/data.h"
#include "look.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QPainter>

static const auto upower = QStringLiteral("org.freedesktop.UPower");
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
    bus.connect(upower, device, properties, QStringLiteral("PropertiesChanged"), this, SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
    auto *w = new QDBusServiceWatcher(upower, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(w, &QDBusServiceWatcher::serviceOwnerChanged, this, &Battery::refresh);
    refresh();
}

void Battery::refresh()
{
    QDBusMessage m = QDBusMessage::createMethodCall(upower, device, properties, QStringLiteral("GetAll"));
    m << QStringLiteral("org.freedesktop.UPower.Device");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        const QDBusPendingReply<QVariantMap> r = *w;
        w->deleteLater();
        const QVariantMap v = r.isError() ? QVariantMap() : r.value();
        m_present = v.value(QStringLiteral("IsPresent")).toBool() && v.value(QStringLiteral("Type")).toUInt() == 2;
        m_percent = qRound(v.value(QStringLiteral("Percentage")).toDouble());
        m_state = v.value(QStringLiteral("State")).toInt();
        m_toEmpty = v.value(QStringLiteral("TimeToEmpty")).toLongLong();
        m_toFull = v.value(QStringLiteral("TimeToFull")).toLongLong();
        Q_EMIT changed();
    });
}

QString Battery::symbol() const { return (charging() ? QStringLiteral("battery-charging-%1") : QStringLiteral("battery-%1")).arg(qBound(0, (m_percent + 5) / 10, 10)); }

static QString span(qint64 seconds)
{
    const qint64 h = seconds / 3600, m = seconds % 3600 / 60;
    return h ? QObject::tr("%1 hr %2 min").arg(h).arg(m, 2, 10, QLatin1Char('0')) : QObject::tr("%1 min").arg(m);
}

QString Battery::summary() const
{
    if (m_state == 4)
        return tr("Fully charged (%1%)").arg(m_percent);
    if (charging())
        return m_toFull > 0 ? tr("%1 until fully charged").arg(span(m_toFull)) : tr("Plugged in, charging");
    return m_toEmpty > 0 ? tr("%1 remaining").arg(span(m_toEmpty)) : tr("On battery");
}

BatteryPanel::BatteryPanel() { connect(Battery::instance(), &Battery::changed, this, qOverload<>(&QWidget::update)); }

void BatteryPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    const Battery *b = Battery::instance();
    p.drawPixmap(20, 32, Labw10::symbol(b->symbol(), 48, Qt::white, devicePixelRatioF()));
    QFont f = Labw10::uiFont(9, QFont::Light);
    f.setPixelSize(40);
    p.setFont(f);
    p.setPen(Qt::white);
    const QString n = QStringLiteral("%1%").arg(b->percent());
    p.drawText(QPoint(88, 70), n);
    const int x = 88 + p.fontMetrics().horizontalAdvance(n) + 14;
    f = Labw10::uiFont();
    f.setPixelSize(14);
    p.setFont(f);
    p.setPen(QColor(0xc8, 0xc8, 0xc8));
    p.drawText(QRect(x, 30, width() - x - 12, 50), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, b->summary());
}
