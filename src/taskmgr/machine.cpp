// SPDX-License-Identifier: GPL-2.0-or-later
#include "machine.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <ctime>

static QByteArray textOf(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}

Machine *Machine::instance()
{
    static auto *m = new Machine;
    return m;
}

void Machine::refresh()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const quint64 now = quint64(t.tv_sec) * 1000000 + quint64(t.tv_nsec) / 1000;
    const double seconds = m_time ? double(now - m_time) / 1e6 : 0;
    if (m_time && seconds < 0.05)
        return;
    m_time = now;
    readDisks(seconds);
    readConnections(seconds);
}

void Machine::readDisks(double seconds)
{
    static const QRegularExpression real(QStringLiteral("^(sd[a-z]+|vd[a-z]+|xvd[a-z]+|hd[a-z]+|nvme\\d+n\\d+|mmcblk\\d+)$"));
    QList<Disk> disks;
    for (const QString &name : QDir(QStringLiteral("/sys/block")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString dir = QStringLiteral("/sys/block/%1/").arg(name);
        if (!real.match(name).hasMatch() || textOf(dir + QStringLiteral("size")).toULongLong() == 0)
            continue;
        const auto v = textOf(dir + QStringLiteral("stat")).simplified().split(' ');
        if (v.size() < 11)
            continue;
        // accesses, sectors and ms for reading and writing, and the ms in which the disk had something to do
        const quint64 count = v[0].toULongLong() + v[4].toULongLong(), waited = v[3].toULongLong() + v[7].toULongLong();
        const Counts now{{v[2].toULongLong() * 512, v[6].toULongLong() * 512, v[9].toULongLong(), count, waited}}, old = m_before.value(u'd' + name, now);
        Disk d;
        d.name = name;
        if (seconds > 0) {
            d.read = double(now.a[0] - old.a[0]) / seconds;
            d.written = double(now.a[1] - old.a[1]) / seconds;
            d.active = qMin(100.0, double(now.a[2] - old.a[2]) / seconds / 10);
            d.response = now.a[3] > old.a[3] ? double(now.a[4] - old.a[4]) / double(now.a[3] - old.a[3]) : 0;
        }
        m_before.insert(u'd' + name, now);
        disks << d;
    }
    m_disks = disks;
}

void Machine::readConnections(double seconds)
{
    // The connection with the default route, the one with the smallest metric first
    QString primary;
    uint best = ~0u;
    for (const QByteArray &line : textOf(QStringLiteral("/proc/net/route")).split('\n').mid(1)) {
        const auto f = line.simplified().split(' ');
        if (f.size() > 7 && f[1] == "00000000" && f[7] == "00000000" && f[6].toUInt() < best) {
            best = f[6].toUInt();
            primary = QString::fromLatin1(f[0]);
        }
    }
    m_primary = primary;

    QList<Connection> connections;
    for (const QString &name : QDir(QStringLiteral("/sys/class/net")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString dir = QStringLiteral("/sys/class/net/%1/").arg(name);
        const QByteArray state = textOf(dir + QStringLiteral("operstate"));
        const bool hardware = QFile::exists(dir + QStringLiteral("device"));
        // Real adapters that are connected, and tunnels such as a VPN. Not the ones that containers and virtual machines make.
        if (name == u"lo" || state == "down" || state == "dormant" || (!hardware && textOf(dir + QStringLiteral("type")).toInt() == 1))
            continue;
        const Counts now{{textOf(dir + QStringLiteral("statistics/rx_bytes")).toULongLong(), textOf(dir + QStringLiteral("statistics/tx_bytes")).toULongLong()}}, old = m_before.value(u'n' + name, now);
        Connection c;
        c.name = name;
        if (seconds > 0) {
            c.received = 8 * double(now.a[0] - old.a[0]) / seconds;
            c.sent = 8 * double(now.a[1] - old.a[1]) / seconds;
        }
        const int speed = textOf(dir + QStringLiteral("speed")).toInt();
        c.speed = speed > 0 ? speed * 1e6 : QFile::exists(dir + QStringLiteral("wireless")) ? 300e6 : 0;
        m_before.insert(u'n' + name, now);
        connections << c;
    }
    m_connections = connections;
}

double Machine::diskActive() const
{
    double most = 0;
    for (const Disk &d : m_disks)
        most = qMax(most, d.active);
    return most;
}

double Machine::networkUse() const
{
    for (const Connection &c : m_connections)
        if (c.name == m_primary && c.speed > 0)
            return qMin(100.0, 100 * qMax(c.received, c.sent) / c.speed);
    return 0;
}
