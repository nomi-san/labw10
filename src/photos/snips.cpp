// SPDX-License-Identifier: GPL-2.0-or-later
#include "snips.h"
#include "common/pipes.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QHash>
#include <QThreadPool>

#include <atomic>
#include <fcntl.h>
#include <memory>
#include <unistd.h>

static QDBusMessage call(const QString &what)
{
    const auto shell = QStringLiteral("org.labw10.Shell");
    return QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, what);
}

QList<uint> Snips::numbers()
{
    const QDBusReply<QList<uint>> r = QDBusConnection::sessionBus().call(call(QStringLiteral("Snips")), QDBus::Block, 1000);
    return r.isValid() ? r.value() : QList<uint>();
}

QByteArray Snips::read(uint number)
{
    int ends[2];
    if (pipe2(ends, O_CLOEXEC))
        return {};
    {
        QDBusMessage m = call(QStringLiteral("SnipPicture"));
        m << number << QVariant::fromValue(QDBusUnixFileDescriptor(ends[1]));
        QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    }
    close(ends[1]); // Only the shell has it now, so reading ends when it has written everything.
    const QByteArray png = Pipes::read(ends[0]);
    return Pipes::isWhole(png) ? png : QByteArray();
}

// One after another
static QThreadPool &pool()
{
    static QThreadPool p;
    p.setMaxThreadCount(1);
    return p;
}

void Snips::finish() { pool().waitForDone(); }

void Snips::change(uint number, const std::function<QByteArray()> &png)
{
    int ends[2];
    if (pipe2(ends, O_CLOEXEC))
        return;
    {
        QDBusMessage m = call(QStringLiteral("SetSnip"));
        m << number << QVariant::fromValue(QDBusUnixFileDescriptor(ends[0]));
        QDBusConnection::sessionBus().asyncCall(m);
    }
    close(ends[0]);
    // Of several states that wait, only the newest one is needed.
    static QHash<uint, std::shared_ptr<std::atomic<int>>> all;
    auto &newest = all[number];
    if (!newest)
        newest = std::make_shared<std::atomic<int>>(0);
    pool().start([newest, run = ++*newest, end = ends[1], png] { Pipes::write(end, run == *newest ? png() : QByteArray()); });
}
