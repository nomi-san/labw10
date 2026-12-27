// SPDX-License-Identifier: GPL-2.0-or-later
#include "startup.h"
#include "common/apps.h"
#include "common/appscope.h"

#include <QFile>

#include <unistd.h>

static constexpr int gap = 250, period = 15000; // ms: between two programs, and how long each is measured

// Goes before each command and lets it wait until it has its group (AppScope). What a program starts earlier would not belong to
// the group and would run on after signing out.
static const auto waiting = QStringLiteral(R"(/bin/sh -c "for i in 1 2 3 4 5 6 7 8 9; do grep -q /app-labw10- /proc/self/cgroup && break; sleep .05; done; exec \"\$@\"" sh )");

static QByteArray textOf(const QString &file)
{
    QFile f(file);
    return f.open(QFile::ReadOnly) ? f.readAll() : QByteArray();
}

static qint64 numberIn(const QByteArray &text, const char *key)
{
    const qsizetype at = text.indexOf(key);
    return at < 0 ? 0 : text.mid(at + qsizetype(qstrlen(key)), 24).simplified().split(' ').first().toLongLong();
}

// The groups of the programs that were started, for the script "shutdown". labw10-session removes it when the next session starts.
static QString listFile() { return qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/labw10-started"); }

void Startup::begin(QObject *parent)
{
    QFile once(listFile());
    if (once.open(QFile::WriteOnly | QFile::NewOnly))
        new Startup(parent);
}

Startup::Startup(QObject *parent) : QObject(parent)
{
    for (const StartupItem &i : Autostart::items())
        if (i.enabled)
            m_waiting << i;
    connect(&m_measuring, &QTimer::timeout, this, &Startup::measure);
    m_measuring.setInterval(500);
    QTimer::singleShot(1000, this, &Startup::next); // the desktop comes first
}

void Startup::next()
{
    if (m_waiting.isEmpty()) {
        if (m_running.isEmpty())
            deleteLater();
        return;
    }
    const StartupItem i = m_waiting.takeFirst();
    qint64 pid = 0;
    const auto heard = connect(Apps::instance(), &Apps::started, this, [&pid](const QString &, qint64 p) { pid = p; });
    if (Apps::run(waiting + i.exec, i.terminal, i.path, i.id)) {
        m_running << Program{i.id, {}, pid, 0, 0, {}};
        m_running.last().since.start();
        m_measuring.start();
        if (QFile list(listFile()); list.open(QFile::WriteOnly | QFile::Append))
            list.write(AppScope::nameFor(i.id, pid).toLatin1() + '\n');
    }
    disconnect(heard);
    QTimer::singleShot(gap, this, &Startup::next);
}

void Startup::measure()
{
    for (qsizetype i = m_running.size() - 1; i >= 0; --i) {
        Program &p = m_running[i];
        if (p.group.isEmpty())
            if (const QString g = QString::fromLocal8Bit(textOf(QStringLiteral("/proc/%1/cgroup").arg(p.pid))).section(QStringLiteral("0::"), 1).trimmed(); g.contains(u"/app-labw10-"))
                p.group = QStringLiteral("/sys/fs/cgroup") + g;
        if (!p.group.isEmpty()) {
            p.cpu = qMax(p.cpu, numberIn(textOf(p.group + QStringLiteral("/cpu.stat")), "usage_usec ") / 1000);
            qint64 disk = 0;
            for (const QByteArray &pid : textOf(p.group + QStringLiteral("/cgroup.procs")).split('\n'))
                if (!pid.isEmpty()) {
                    const QByteArray io = textOf(QStringLiteral("/proc/%1/io").arg(QLatin1StringView(pid)));
                    disk += numberIn(io, "\nread_bytes: ") + numberIn(io, "\nwrite_bytes: ");
                }
            p.disk = qMax(p.disk, disk);
        }
        // The program itself counts from its first moment, before it had a group.
        const QList<QByteArray> stat = textOf(QStringLiteral("/proc/%1/stat").arg(p.pid)).split(')').last().split(' ');
        static const qint64 tick = 1000 / sysconf(_SC_CLK_TCK);
        p.cpu = qMax(p.cpu, tick * (stat.value(12).toLongLong() + stat.value(13).toLongLong() + stat.value(14).toLongLong() + stat.value(15).toLongLong()));
        const bool gone = p.group.isEmpty() ? !QFile::exists(QStringLiteral("/proc/%1").arg(p.pid)) : !QFile::exists(p.group);
        if (gone || p.since.hasExpired(period)) {
            if (gone || !p.group.isEmpty()) // else systemd is not there, and nothing is known
                Autostart::setMeasured(p.id, p.cpu, p.disk);
            m_running.removeAt(i);
        }
    }
    if (m_running.isEmpty()) {
        m_measuring.stop();
        if (m_waiting.isEmpty())
            deleteLater();
    }
}
