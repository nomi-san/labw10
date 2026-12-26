// SPDX-License-Identifier: GPL-2.0-or-later
#include "processes.h"
#include "machine.h"
#include "state.h"
#include "usagereader.h"

#include <QFile>
#include <QSettings>

#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// These files are read hundreds of times per second, so this does without the comfort of QFile.
static qsizetype readAt(int dir, const char *name, char *to, size_t room)
{
    const int f = openat(dir, name, O_RDONLY | O_CLOEXEC);
    if (f < 0)
        return -1;
    qsizetype n = 0;
    for (ssize_t r; size_t(n) < room - 1 && (r = read(f, to + n, room - 1 - size_t(n))) > 0;)
        n += r;
    close(f);
    to[n] = 0;
    return n;
}

Processes *Processes::instance()
{
    static auto *p = new Processes;
    return p;
}

Processes::Processes()
{
    connect(&m_timer, &QTimer::timeout, this, &Processes::next);
    setSpeed(Speed(qBound(0, state().value(QStringLiteral("speed"), int(Normal)).toInt(), int(Low))));
    refresh();
    next();
    QTimer::singleShot(300, this, &Processes::next); // the first numbers need two looks
}

uint Processes::me() { return getuid(); }

quint64 Processes::allMemory()
{
    static const quint64 bytes = quint64(sysconf(_SC_PHYS_PAGES)) * quint64(sysconf(_SC_PAGESIZE));
    return bytes;
}

void Processes::setSpeed(Speed s)
{
    m_speed = s;
    if (s != Paused)
        state().setValue(QStringLiteral("speed"), int(s));
    if (s == Paused)
        m_timer.stop();
    else
        m_timer.start(s == High ? 500 : s == Low ? 4000 : 1000);
}

const Process *Processes::byId(quint64 id) const
{
    const auto it = m_all.constFind(int(id & 0x3fffff));
    if (it != m_all.constEnd() && it->id() == id)
        return &*it;
    for (const Process &p : m_all)
        if (p.id() == id)
            return &p;
    return nullptr;
}

void Processes::readOnce(Process &p, int dir)
{
    char buffer[4096];
    ssize_t n = readlinkat(dir, "exe", buffer, sizeof buffer - 1);
    if (n > 0) {
        p.file = QFile::decodeName(QByteArray(buffer, n));
        p.file.remove(QStringLiteral(" (deleted)"));
    }
    n = readAt(dir, "cmdline", buffer, sizeof buffer);
    if (n > 0) {
        while (n && !buffer[n - 1])
            --n;
        // Some programs write a title for themselves here. Then the first word is not the name of a file.
        const QString first = QString::fromLocal8Bit(buffer);
        for (ssize_t i = 0; i < n; ++i)
            if (!buffer[i])
                buffer[i] = ' ';
        p.command = QString::fromLocal8Bit(buffer, n);
        if (p.file.isEmpty() && first.startsWith(u'/') && QFile::exists(first)) // of another user
            p.file = first;
        // The kernel cuts names after 15 letters.
        const QString name = first.section(u'/', -1);
        if (p.name.size() == 15 && name.startsWith(p.name))
            p.name = name;
        else if (const QString file = p.file.section(u'/', -1); p.name.size() == 15 && file.startsWith(p.name))
            p.name = file;
        else if (p.name == u"Isolated Web Co") // the names that Firefox gives its parts
            p.name = QStringLiteral("Isolated Web Content");
        else if (p.name == u"Privileged Cont")
            p.name = QStringLiteral("Privileged Content");
    }
    if (readAt(dir, "cgroup", buffer, sizeof buffer) > 0) {
        QString path = QString::fromLocal8Bit(buffer).section(QStringLiteral("0::"), 1).section(u'\n', 0, 0);
        const qsizetype user = path.indexOf(u"/user@");
        p.ofUser = user >= 0;
        if (p.ofUser)
            path = path.mid(path.indexOf(u'/', user + 1));
        const QStringList parts = path.split(u'/', Qt::SkipEmptyParts);
        for (auto it = parts.rbegin(); it != parts.rend() && p.unit.isEmpty(); ++it)
            if (it->endsWith(u".service") || it->endsWith(u".scope"))
                p.unit = *it;
        p.plumbing = p.ofUser && (parts.contains(QStringLiteral("session.slice")) || parts.contains(QStringLiteral("init.scope")));
    }
}

void Processes::rest(bool on)
{
    if (std::exchange(m_resting, on) && !on)
        next();
}

void Processes::next()
{
    if (m_resting) {
        Machine::instance()->refresh();
        Q_EMIT changed();
        return;
    }
    if (std::exchange(m_asking, true))
        return; // the helper is slow
    UsageReader::instance()->read([this] {
        m_asking = false;
        Machine::instance()->refresh();
        refresh();
    });
}

void Processes::refresh()
{
    static const quint64 page = quint64(sysconf(_SC_PAGESIZE));
    char buffer[4096];

    quint64 ticks = 0, idle = 0;
    if (readAt(AT_FDCWD, "/proc/stat", buffer, sizeof buffer) > 0) {
        char *at = buffer + 4;
        for (int i = 0; i < 8; ++i) {
            const quint64 v = strtoull(at, &at, 10);
            ticks += v;
            if (i == 3 || i == 4)
                idle += v;
        }
    }
    const double passed = double(ticks - m_ticks);
    const bool first = !m_ticks;
    m_cpu = first || passed <= 0 ? 0 : 100 * (1 - double(idle - m_idle) / passed);

    QHash<int, Process> now;
    now.reserve(m_all.size() + 16);
    quint64 kernel = 0;
    m_kernelThreads = 0;
    DIR *proc = opendir("/proc");
    while (const dirent *e = proc ? readdir(proc) : nullptr) {
        const int pid = atoi(e->d_name);
        if (pid <= 0)
            continue;
        const int dir = openat(dirfd(proc), e->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dir < 0)
            continue;
        const auto done = qScopeGuard([dir] { close(dir); });
        if (readAt(dir, "stat", buffer, sizeof buffer) <= 0)
            continue;
        const char *open = strchr(buffer, '('), *end = strrchr(buffer, ')');
        if (!open || !end)
            continue;
        quint64 v[23] = {}; // the numbers after the state, which is number 3 in the manual
        const char *at = end + 3;
        for (int i = 4; i <= 22; ++i)
            v[i] = strtoull(at, const_cast<char **>(&at), 10);
        const quint64 used = v[14] + v[15];
        if (v[9] & 0x00200000) { // one of the kernel's own
            kernel += used;
            ++m_kernelThreads;
            continue;
        }
        Process p;
        const auto old = m_all.constFind(pid);
        const QString name = QString::fromUtf8(open + 1, end - open - 1);
        const bool known = old != m_all.constEnd() && old->start == v[22];
        if (known) {
            p = *old;
            p.cpu = passed > 0 && used >= old->ticks ? 100 * double(used - old->ticks) / passed : 0;
        }
        p.pid = pid;
        p.start = v[22];
        p.parent = int(v[4]);
        p.state = end[2];
        p.nice = int(qint64(v[19]));
        p.threads = int(v[20]);
        p.ticks = used;
        // A process that has just started becomes another program soon.
        if (!known || !p.name.startsWith(name)) { // the kernel's name is the beginning of ours
            struct stat s;
            p.owner = fstat(dir, &s) ? 0 : s.st_uid;
            p.name = name;
            p.unit.clear();
            readOnce(p, dir);
        }
        if (readAt(dir, "statm", buffer, sizeof buffer) > 0) {
            char *b = buffer;
            strtoull(b, &b, 10);
            const quint64 resident = strtoull(b, &b, 10), shared = strtoull(b, &b, 10);
            p.memory = (resident > shared ? resident - shared : 0) * page;
            p.shared = shared * page;
        }
        now.insert(pid, p);
    }
    if (proc)
        closedir(proc);

    m_kernelCpu = first || passed <= 0 || kernel < m_kernelTicks ? 0 : 100 * double(kernel - m_kernelTicks) / passed;
    m_kernelTicks = kernel;
    m_ticks = ticks;
    m_idle = idle;
    m_all = std::move(now);
    Q_EMIT changed();
}
