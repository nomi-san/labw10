// SPDX-License-Identifier: GPL-2.0-or-later
#include "ending.h"
#include "processes.h"

#include <QCoreApplication>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QTimer>

#include <csignal>

namespace Ending {

static QString tr(const char *text) { return QCoreApplication::translate("Ending", text); }

// A question in the style of Windows: a blue line of text, an explanation, and two buttons
static bool sure(QWidget *window, const QString &question, const QString &why, const QString &yes)
{
    QMessageBox b(QMessageBox::NoIcon, tr("Task Manager"), QStringLiteral("<span style='font-size:12pt; color:#003399'>%1</span>").arg(question.toHtmlEscaped()), QMessageBox::NoButton, window);
    b.setInformativeText(why);
    QPushButton *ok = b.addButton(yes, QMessageBox::AcceptRole), *cancel = b.addButton(QMessageBox::Cancel);
    b.setDefaultButton(cancel);
    b.exec();
    return b.clickedButton() == ok;
}

static QList<int> stillThere(const QList<quint64> &ids)
{
    Processes::instance()->refresh();
    QList<int> pids;
    for (quint64 id : ids)
        if (const Process *p = Processes::instance()->byId(id); p && p->state != 'Z')
            pids << p->pid;
    return pids;
}

// As root, after Linux has asked for the password
static void sendAsRoot(QWidget *window, const QString &signal, const QList<int> &pids, std::function<void(bool)> then)
{
    QStringList args{QStringLiteral("kill"), QStringLiteral("-s"), signal, QStringLiteral("--")};
    for (int pid : pids)
        args << QString::number(pid);
    auto *p = new QProcess(window);
    QObject::connect(p, &QProcess::finished, p, [p, then](int code) {
        p->deleteLater();
        then(code == 0);
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [p] { p->deleteLater(); });
    p->start(QStringLiteral("pkexec"), args);
}

void end(QWidget *window, const QList<int> &processes, const QString &name, bool warn)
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
    if (ids.isEmpty())
        return;
    if ((foreign || warn)
        && !sure(window, tr("Do you want to end the system process '%1'?").arg(name),
                 tr("Ending this process can make the computer unusable or shut it down, and you will lose any data that hasn't been saved. Are you sure you want to continue?"), tr("End process")))
        return;

    const QPointer<QWidget> w = window;
    if (foreign) {
        const QList<int> first = stillThere(ids);
        if (first.isEmpty())
            return;
        sendAsRoot(window, QStringLiteral("TERM"), first, [w, ids, name](bool sent) {
            if (!sent || !w)
                return;
            QTimer::singleShot(4000, w, [w, ids, name] {
                const QList<int> left = stillThere(ids);
                if (!left.isEmpty() && w
                    && sure(w, tr("%1 is still running. Do you want to end it by force?").arg(name), tr("It has been asked to close and did not. Data that it has not saved yet will be lost."), tr("End process")))
                    sendAsRoot(w, QStringLiteral("KILL"), left, [](bool) {});
            });
        });
        return;
    }

    // Browsers and others with many processes close properly if only the main one is asked.
    const auto send = [](const QList<int> &pids, int signal) {
        for (int pid : pids) {
            kill(pid, signal);
            kill(pid, SIGCONT); // a stopped one would not notice
        }
    };
    send(stillThere(ids).mid(0, 1), SIGTERM);
    QTimer::singleShot(1500, qApp, [ids, send] { send(stillThere(ids), SIGTERM); });
    QTimer::singleShot(4000, qApp, [ids, send] { send(stillThere(ids), SIGKILL); });
}

} // namespace Ending
