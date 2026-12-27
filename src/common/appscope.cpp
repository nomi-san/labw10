// SPDX-License-Identifier: GPL-2.0-or-later
#include "appscope.h"
#include "apps.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusVariant>

// The types that systemd wants: a list of properties, and an empty list of further units
struct Property {
    QString name;
    QDBusVariant value;
};
struct Further {
    QString name;
    QList<Property> properties;
};
Q_DECLARE_METATYPE(Property)
Q_DECLARE_METATYPE(Further)

static QDBusArgument &operator<<(QDBusArgument &a, const Property &p)
{
    a.beginStructure();
    a << p.name << p.value;
    a.endStructure();
    return a;
}
static const QDBusArgument &operator>>(const QDBusArgument &a, Property &p)
{
    a.beginStructure();
    a >> p.name >> p.value;
    a.endStructure();
    return a;
}
static QDBusArgument &operator<<(QDBusArgument &a, const Further &f)
{
    a.beginStructure();
    a << f.name << f.properties;
    a.endStructure();
    return a;
}
static const QDBusArgument &operator>>(const QDBusArgument &a, Further &f)
{
    a.beginStructure();
    a >> f.name >> f.properties;
    a.endStructure();
    return a;
}

namespace AppScope {

QString nameFor(const QString &id, qint64 pid)
{
    QString name; // only letters, digits, dots and the like are allowed
    for (const char c : id.toUtf8())
        name += QChar::isLetterOrNumber(uchar(c)) && uchar(c) < 128 || c == '.' || c == '_' ? QString(QLatin1Char(c)) : QStringLiteral("\\x%1").arg(uchar(c), 2, 16, QLatin1Char('0'));
    return QStringLiteral("app-labw10-%1-%2.scope").arg(name).arg(pid);
}

static void make(const QString &id, qint64 pid)
{
    auto m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                            QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartTransientUnit"));
    const QList<Property> properties{
        {QStringLiteral("PIDs"), QDBusVariant(QVariant::fromValue(QList<uint>{uint(pid)}))},
        {QStringLiteral("Slice"), QDBusVariant(QStringLiteral("app.slice"))},
        {QStringLiteral("CollectMode"), QDBusVariant(QStringLiteral("inactive-or-failed"))},
    };
    m << nameFor(id, pid) << QStringLiteral("fail") << QVariant::fromValue(properties) << QVariant::fromValue(QList<Further>());
    QDBusConnection::sessionBus().asyncCall(m); // without systemd nothing happens, and the program runs as before
}

void install()
{
    qDBusRegisterMetaType<Property>();
    qDBusRegisterMetaType<QList<Property>>();
    qDBusRegisterMetaType<Further>();
    qDBusRegisterMetaType<QList<Further>>();
    qDBusRegisterMetaType<QList<uint>>();
    QObject::connect(Apps::instance(), &Apps::started, Apps::instance(), &make);
}

} // namespace AppScope
