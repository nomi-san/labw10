// SPDX-License-Identifier: GPL-2.0-or-later
#include "units.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

Units *Units::instance()
{
    static auto *u = new Units;
    return u;
}

QString Units::description(const QString &name, bool ofUser) const { return m_units[ofUser].value(name).description; }

void Units::refresh()
{
    ask(false);
    ask(true);
}

void Units::ask(bool ofUser)
{
    const QDBusConnection bus = ofUser ? QDBusConnection::sessionBus() : QDBusConnection::systemBus();
    auto m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                            QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("ListUnitsByPatterns"));
    m << QStringList() << QStringList{QStringLiteral("*.service"), QStringLiteral("*.scope")};
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, ofUser] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
            return;
        QHash<QString, Unit> now;
        const auto a = r.arguments().constFirst().value<QDBusArgument>();
        a.beginArray();
        while (!a.atEnd()) {
            Unit u;
            QString load, active, sub, follows, jobType;
            QDBusObjectPath path, job;
            uint jobId;
            a.beginStructure();
            a >> u.name >> u.description >> load >> active >> sub >> follows >> path >> jobId >> jobType >> job;
            a.endStructure();
            u.path = path.path();
            u.ofUser = ofUser;
            u.running = sub == u"running";
            now.insert(u.name, u);
        }
        a.endArray();
        m_units[ofUser] = std::move(now);
        Q_EMIT changed();
    });
}
