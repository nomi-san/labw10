// SPDX-License-Identifier: GPL-2.0-or-later
#include "scheduling.h"
#include "ask.h"
#include "checkdialog.h"
#include "processes.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QPointer>

#include <cerrno>
#include <sched.h>
#include <sys/resource.h>

namespace Scheduling {

static QString tr(const char *text) { return QCoreApplication::translate("Scheduling", text); }

Priority priorityOf(int nice) { return nice <= -8 ? High : nice < 0 ? AboveNormal : nice == 0 ? Normal : nice < 10 ? BelowNormal : Low; }

static int niceOf(Priority p)
{
    static constexpr int values[] = {-10, -5, 0, 5, 19};
    return values[p];
}

QString nameOf(Priority p)
{
    static const char *const names[] = {QT_TRANSLATE_NOOP("Scheduling", "High"), QT_TRANSLATE_NOOP("Scheduling", "Above normal"), QT_TRANSLATE_NOOP("Scheduling", "Normal"), QT_TRANSLATE_NOOP("Scheduling", "Below normal"), QT_TRANSLATE_NOOP("Scheduling", "Low")};
    return tr(names[p]);
}

// Linux keeps both for each thread, not for the process.
static QStringList threadsOf(int pid) { return QDir(QStringLiteral("/proc/%1/task").arg(pid)).entryList(QDir::Dirs | QDir::NoDotAndDotDot); }

void setPriority(QWidget *window, int pid, const QString &name, Priority p)
{
    if (!Ask::sure(window, tr("Do you want to change the priority of '%1'?").arg(name), tr("Changing the priority of certain processes could cause system instability."), tr("Change priority")))
        return;
    const QStringList threads = threadsOf(pid);
    const int nice = niceOf(p);
    bool allowed = !threads.isEmpty();
    for (const QString &t : threads)
        if (setpriority(PRIO_PROCESS, id_t(t.toUInt()), nice) != 0 && errno != ESRCH) {
            allowed = false;
            break;
        }
    if (allowed) {
        Processes::instance()->refresh();
        return;
    }
    if (threads.isEmpty())
        return;
    const QPointer<QWidget> w = window;
    Ask::asRoot(window, QStringList{QStringLiteral("/usr/bin/renice"), QStringLiteral("-n"), QString::number(nice), QStringLiteral("-p")} + threads, [w, pid, nice](bool worked) {
        Processes::instance()->refresh();
        const auto p = Processes::instance()->all().constFind(pid);
        if (w && !worked && p != Processes::instance()->all().constEnd() && p->nice != nice) // a thread that has ended does not count
            Ask::failed(w, tr("Unable to change priority"));
    });
}

// The processors that are switched on, such as "0-7,9"
static QList<int> processors()
{
    QList<int> l;
    QFile f(QStringLiteral("/sys/devices/system/cpu/online"));
    if (f.open(QFile::ReadOnly))
        for (const QByteArray &part : f.readAll().trimmed().split(',')) {
            const int first = part.split('-').first().toInt(), last = part.split('-').last().toInt();
            for (int i = first; i <= last; ++i)
                l << i;
        }
    return l;
}

void chooseProcessors(QWidget *window, int pid, const QString &name)
{
    constexpr int most = 4096;
    const size_t size = CPU_ALLOC_SIZE(most);
    cpu_set_t *set = CPU_ALLOC(most);
    const auto free = qScopeGuard([set] { CPU_FREE(set); });
    if (sched_getaffinity(pid, size, set) != 0)
        return Ask::failed(window, tr("Unable to access or set process affinity"));

    CheckDialog d(window, tr("Processor affinity"), tr("Which processors are allowed to run \"%1\"?").arg(name), tr("<All Processors>"));
    const QList<int> all = processors();
    for (int i : all)
        d.add(tr("CPU %1").arg(i), CPU_ISSET_S(i, size, set));
    if (d.exec() != QDialog::Accepted)
        return;

    CPU_ZERO_S(size, set);
    QStringList list;
    for (int i : d.checked()) {
        CPU_SET_S(all[i], size, set);
        list << QString::number(all[i]);
    }
    bool allowed = true;
    for (const QString &t : threadsOf(pid))
        if (sched_setaffinity(t.toInt(), size, set) != 0 && errno != ESRCH)
            allowed = false;
    if (allowed)
        return;
    const QPointer<QWidget> w = window;
    Ask::asRoot(window, {QStringLiteral("/usr/bin/taskset"), QStringLiteral("-a"), QStringLiteral("-c"), QStringLiteral("-p"), list.join(u','), QString::number(pid)}, [w](bool worked) {
        if (w && !worked)
            Ask::failed(w, tr("Unable to access or set process affinity"));
    });
}

} // namespace Scheduling
