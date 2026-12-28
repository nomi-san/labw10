// SPDX-License-Identifier: GPL-2.0-or-later
#include "awake.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <algorithm>

static const auto saver = QStringLiteral("org.freedesktop.ScreenSaver"), power = QStringLiteral("org.freedesktop.PowerManagement");

Awake::Awake(QObject *parent) : QDBusVirtualObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_programs.setConnection(bus);
    m_programs.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_programs, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &program) { // it ended without a word
        m_programs.removeWatchedService(program);
        if (m_wishes.removeIf([&](const Wish &w) { return w.from == program; }))
            Q_EMIT changed();
    });
    for (const char *path : {"/org/freedesktop/ScreenSaver", "/ScreenSaver", "/org/freedesktop/PowerManagement/Inhibit"})
        bus.registerVirtualObject(QLatin1StringView(path), this);
    for (const QString &name : {saver, power})
        if (!bus.registerService(name))
            qWarning("another program already answers for %s", qPrintable(name));
}

bool Awake::screen() const
{
    return std::any_of(m_wishes.cbegin(), m_wishes.cend(), [](const Wish &w) { return w.screen; });
}

QString Awake::introspect(const QString &path) const
{
    return QStringLiteral("<interface name=\"%1\">"
                          "<method name=\"Inhibit\"><arg type=\"s\" name=\"program\"/><arg type=\"s\" name=\"reason\"/><arg type=\"u\" name=\"cookie\" direction=\"out\"/></method>"
                          "<method name=\"UnInhibit\"><arg type=\"u\" name=\"cookie\"/></method>%2</interface>")
        .arg(path.contains(u"Power") ? power + QStringLiteral(".Inhibit") : saver,
             path.contains(u"Power") ? QStringLiteral("<method name=\"HasInhibit\"><arg type=\"b\" direction=\"out\"/></method>") : QStringLiteral("<method name=\"SimulateUserActivity\"/>"));
}

bool Awake::handleMessage(const QDBusMessage &message, const QDBusConnection &bus)
{
    const QString what = message.member(), from = message.service();
    if (what == u"Inhibit" && message.signature() == u"ss") {
        m_wishes.append({++m_last, from, !message.path().contains(u"Power")});
        m_programs.addWatchedService(from);
        bus.send(message.createReply(m_last));
        Q_EMIT changed();
    } else if (what == u"UnInhibit" && message.signature() == u"u") {
        const uint number = message.arguments().constFirst().toUInt();
        const bool gone = m_wishes.removeIf([&](const Wish &w) { return w.number == number; });
        if (std::none_of(m_wishes.cbegin(), m_wishes.cend(), [&](const Wish &w) { return w.from == from; }))
            m_programs.removeWatchedService(from);
        bus.send(message.createReply());
        if (gone)
            Q_EMIT changed();
    } else if (what == u"HasInhibit") {
        bus.send(message.createReply(computer()));
    } else if (what == u"SimulateUserActivity") {
        bus.send(message.createReply());
        Q_EMIT touched();
    } else {
        return false;
    }
    return true;
}
