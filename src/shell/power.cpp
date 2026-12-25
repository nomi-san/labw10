// SPDX-License-Identifier: GPL-2.0-only
#include "power.h"
#include "common/data.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QProcess>
#include <csignal>

static QDBusMessage login(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                          QStringLiteral("org.freedesktop.login1.Manager"), method);
}

static void request(const QString &method)
{
    QDBusMessage m = login(method);
    m << true; // polkit may ask for a password
    QDBusConnection::systemBus().asyncCall(m);
}

namespace Power {

void lock()
{
    // One plain colour until there is a proper lock screen
    QProcess::startDetached(QStringLiteral("swaylock"),
                            {QStringLiteral("-f"), QStringLiteral("-c"), QStringLiteral("004e8c"), QStringLiteral("--font"), QStringLiteral("Selawik"),
                             QStringLiteral("--indicator-radius"), QStringLiteral("70"), QStringLiteral("--inside-color"), QStringLiteral("00000000"),
                             QStringLiteral("--ring-color"), QStringLiteral("ffffff66"), QStringLiteral("--key-hl-color"), QStringLiteral("ffffff"),
                             QStringLiteral("--line-color"), QStringLiteral("00000000"), QStringLiteral("--separator-color"), QStringLiteral("00000000")});
}

void signOut()
{
    // labwc tells its children which process to end
    if (const qint64 pid = qEnvironmentVariableIntValue("LABWC_PID"))
        kill(pid, SIGTERM);
}

void sleep() { request(QStringLiteral("Suspend")); }
void restart() { request(QStringLiteral("Reboot")); }
void shutDown() { request(QStringLiteral("PowerOff")); }

bool canSleep()
{
    const QDBusReply<QString> r = QDBusConnection::systemBus().call(login(QStringLiteral("CanSuspend")), QDBus::Block, 500);
    return r.isValid() && r.value() != u"no" && r.value() != u"na";
}

} // namespace Power
