// SPDX-License-Identifier: GPL-2.0-or-later
#include "power.h"
#include "common/data.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QProcess>
#include <QSettings>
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

// One plain colour until there is a proper lock screen. With -f, swaylock returns as soon as the screen is locked.
static QStringList lockArguments()
{
    return {QStringLiteral("-f"), QStringLiteral("-c"), QStringLiteral("004e8c"), QStringLiteral("--font"), Labw10::fontName(),
            QStringLiteral("--indicator-radius"), QStringLiteral("70"), QStringLiteral("--inside-color"), QStringLiteral("00000000"),
            QStringLiteral("--ring-color"), QStringLiteral("ffffff66"), QStringLiteral("--key-hl-color"), QStringLiteral("ffffff"),
            QStringLiteral("--line-color"), QStringLiteral("00000000"), QStringLiteral("--separator-color"), QStringLiteral("00000000")};
}

// While this holds logind's file descriptor, logind waits a few seconds before it lets the computer sleep. That is enough
// to lock the screen first, so nobody sees the desktop after waking the computer up.
class SleepLock : public QObject
{
    Q_OBJECT
public:
    SleepLock()
    {
        QDBusConnection bus = QDBusConnection::systemBus();
        bus.connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                    QStringLiteral("PrepareForSleep"), this, SLOT(prepare(bool)));
        QDBusMessage m = login(QStringLiteral("GetSessionByPID"));
        m << uint(0); // this program's own session
        auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            if (const QDBusPendingReply<QDBusObjectPath> session = *w; session.isValid())
                QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"), session.value().path(),
                                                     QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("Lock"), this, SLOT(lockNow()));
        });
        hold();
    }

private Q_SLOTS:
    void lockNow() { Power::lock(); }
    void prepare(bool sleeping)
    {
        if (!sleeping)
            return hold();
        if (!Labw10::settings().value(QStringLiteral("power/lockOnSleep"), true).toBool())
            return letGo();
        auto *p = new QProcess(this);
        connect(p, &QProcess::finished, this, [this, p] { p->deleteLater(); letGo(); });
        connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                qWarning("cannot lock the screen: %s", qPrintable(p->errorString()));
                p->deleteLater();
                letGo();
            }
        });
        p->start(QStringLiteral("swaylock"), lockArguments());
    }

private:
    void letGo() { m_hold = QDBusUnixFileDescriptor(); }
    void hold()
    {
        QDBusMessage m = login(QStringLiteral("Inhibit"));
        m << QStringLiteral("sleep") << QStringLiteral("labw10") << QStringLiteral("The screen is locked first") << QStringLiteral("delay");
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            if (const QDBusPendingReply<QDBusUnixFileDescriptor> r = *w; r.isValid())
                m_hold = r.value();
        });
    }
    QDBusUnixFileDescriptor m_hold;
};

namespace Power {

void lock() { QProcess::startDetached(QStringLiteral("swaylock"), lockArguments()); }

void watchSleep() { static auto *watcher = new SleepLock; Q_UNUSED(watcher) }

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

#include "power.moc"
