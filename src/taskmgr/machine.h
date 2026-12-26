// SPDX-License-Identifier: GPL-2.0-or-later
// The computer as a whole: its disks and network connections, and how busy they are.
#pragma once
#include <QHash>
#include <QList>
#include <QString>

struct Disk {
    QString name;                 // such as "sda"
    double active = 0;            // percent of the time
    double read = 0, written = 0; // bytes per second
    double response = 0;          // ms for one access
};

struct Connection {
    QString name;                  // such as "wlan0"
    double received = 0, sent = 0; // bits per second
    double speed = 0;              // bits per second that are possible, 0 if not known
};

class Machine
{
public:
    static Machine *instance();
    void refresh();

    const QList<Disk> &disks() const { return m_disks; }
    const QList<Connection> &connections() const { return m_connections; }
    double diskActive() const; // the busiest one, in percent
    double networkUse() const; // of the connection to the internet, in percent
    QString primary() const { return m_primary; }

private:
    Machine() = default;
    struct Counts {
        quint64 a[6] = {};
    };
    void readDisks(double seconds);
    void readConnections(double seconds);
    QList<Disk> m_disks;
    QList<Connection> m_connections;
    QHash<QString, Counts> m_before;
    QString m_primary;
    quint64 m_time = 0;
};
