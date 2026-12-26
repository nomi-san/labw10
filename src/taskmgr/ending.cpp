// SPDX-License-Identifier: GPL-2.0-or-later
#include "ending.h"
#include "ask.h"
#include "processes.h"

#include <QCoreApplication>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <csignal>

namespace Ending {

static QString tr(const char *text) { return QCoreApplication::translate("Ending", text); }

static QList<int> stillThere(const QList<quint64> &ids)
{
    Processes::instance()->refresh();
    QList<int> pids;
    for (quint64 id : ids)
        if (const ::Process *p = Processes::instance()->byId(id); p && p->state != 'Z')
            pids << p->pid;
    return pids;
}

static void sendAsRoot(QWidget *window, const QString &signal, const QList<int> &pids, std::function<void()> then)
{
    QStringList command{QStringLiteral("/usr/bin/kill"), QStringLiteral("-s"), signal, QStringLiteral("--")};
    for (int pid : pids)
        command << QString::number(pid);
    const QPointer<QWidget> w = window;
    Ask::asRoot(window, command, [w, then, pids](bool worked) {
        if (worked)
            then();
        else if (w && kill(pids.first(), 0) != 0 && errno != ESRCH) // it did not just end by itself in the meantime
            Ask::failed(w, tr("Unable to terminate process"));
    });
}

QList<int> tree(const QList<int> &processes)
{
    QMultiHash<int, int> children;
    for (const ::Process &p : Processes::instance()->all())
        children.insert(p.parent, p.pid);
    QList<int> all = processes;
    for (qsizetype i = 0; i < all.size(); ++i)
        for (auto it = children.constFind(all[i]); it != children.constEnd() && it.key() == all[i]; ++it)
            if (!all.contains(*it))
                all << *it;
    return all;
}

static bool agreed(QWidget *window, const QString &name, bool system, Question question)
{
    if (system && !name.isEmpty())
        return Ask::sure(window, question == Tree ? tr("Do you want to end the process tree of %1?").arg(name) : tr("Do you want to end the system process '%1'?").arg(name),
                         tr("Ending this process can make the computer unusable or shut it down, and you will lose any data that hasn't been saved. Are you sure you want to continue?"),
                         question == Tree ? tr("End process tree") : tr("End process"));
    switch (question) {
    case Process:
        if (name.isEmpty())
            return Ask::sure(window, tr("Do you want to end the selected processes?"),
                             tr("If open programs are associated with the selected processes, they will close and you will lose any unsaved data. If you end a system process, it might result in system instability. Are you sure you want to continue?"), tr("End process"));
        return Ask::sure(window, tr("Do you want to end %1?").arg(name),
                         tr("If an open program is associated with this process, it will close and you will lose any unsaved data. If you end a system process, it might result in system instability. Are you sure you want to continue?"), tr("End process"));
    case Tree:
        if (name.isEmpty())
            return Ask::sure(window, tr("Do you want to end the selected process trees?"),
                             tr("If open programs or processes are associated with the selected process trees, they will close and you will lose any unsaved data. If you end a system process, it might result in system instability. Are you sure you want to continue?"), tr("End process tree"));
        return Ask::sure(window, tr("Do you want to end the process tree of %1?").arg(name),
                         tr("If open programs or processes are associated with this process tree, they will close and you will lose any unsaved data. If you end a system process, it might result in system instability. Are you sure you want to continue?"), tr("End process tree"));
    case Never: break;
    }
    return true;
}

void end(QWidget *window, const QList<int> &processes, const QString &name, bool warn, Question question)
{
    const auto &all = Processes::instance()->all();
    QList<quint64> ids;
    bool foreign = false;
    for (int pid : processes) {
        if (const auto p = all.constFind(pid); p != all.constEnd()) {
            ids << p->id();
            foreign |= p->owner != Processes::me();
        }
    }
    if (ids.isEmpty() || !agreed(window, name, foreign || warn, question))
        return;

    const QPointer<QWidget> w = window;
    if (foreign) {
        const QList<int> first = stillThere(ids);
        if (first.isEmpty())
            return;
        sendAsRoot(window, QStringLiteral("TERM"), first, [w, ids, name] {
            if (!w)
                return;
            QTimer::singleShot(4000, w, [w, ids, name] {
                const QList<int> left = stillThere(ids);
                if (!left.isEmpty() && w
                    && Ask::sure(w, name.isEmpty() ? tr("Some processes are still running. Do you want to end them by force?") : tr("%1 is still running. Do you want to end it by force?").arg(name),
                                 tr("It has been asked to close and did not. Data that it has not saved yet will be lost."), tr("End process")))
                    sendAsRoot(w, QStringLiteral("KILL"), left, [] {});
            });
        });
        return;
    }

    const auto send = [](const QList<int> &pids, int signal) {
        for (int pid : pids) {
            kill(pid, signal);
            kill(pid, SIGCONT); // a stopped one would not notice
        }
    };
    // Browsers and others with many processes close properly if only the main one is asked.
    send(question == Process ? stillThere(ids) : stillThere(ids).mid(0, 1), SIGTERM);
    QTimer::singleShot(1500, qApp, [ids, send] { send(stillThere(ids), SIGTERM); });
    QTimer::singleShot(4000, qApp, [ids, send] { send(stillThere(ids), SIGKILL); });
}

} // namespace Ending
