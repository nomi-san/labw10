// SPDX-License-Identifier: GPL-2.0-or-later
// The services that systemd knows: those of the system and those of the user.
#pragma once
#include <QHash>
#include <QObject>
#include <functional>

class QDBusConnection;
class QDBusObjectPath;

struct Unit {
    enum State { Stopped, Starting, Running, Finished, Stopping, Failed }; // finished: it did its work and has no process
    QString name, description; // the name with its ending, such as "cron.service"
    State state = Stopped;
    bool ofUser = false;
};

class Units : public QObject
{
    Q_OBJECT
public:
    static Units *instance();
    // Without an answer yet, or for a unit that systemd does not know, this is empty.
    QString description(const QString &name, bool ofUser) const;
    // Everything that is installed and can be started. Asks for the files first if that was not done yet.
    QList<Unit> services();
    void refresh();
    void refreshFiles();

    enum Action { Start, Stop, Restart };
    // Linux asks for the password if the service belongs to the system. then: with a reason if it did not work, and not at all
    // if the password was not given.
    void run(Action a, const Unit &u, std::function<void(const QString &problem)> then);

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void jobDone(uint id, const QDBusObjectPath &job, const QString &unit, const QString &result);

private:
    Units();
    static QDBusConnection bus(bool ofUser);
    void ask(bool ofUser);
    void askFiles(bool ofUser);
    QHash<QString, Unit> m_units[2]; // of the system, of the user
    QHash<QString, Unit> m_files[2]; // of those that are only installed
    QHash<QString, std::function<void(const QString &)>> m_jobs;
    bool m_askedFiles = false;
};
