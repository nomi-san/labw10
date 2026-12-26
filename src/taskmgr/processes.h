// SPDX-License-Identifier: GPL-2.0-or-later
// All processes, read from /proc about once per second.
#pragma once
#include <QHash>
#include <QObject>
#include <QTimer>

struct Process {
    int pid = 0, parent = 0;
    uint owner = 0;
    quint64 start = 0;    // clock ticks after the start of the computer
    char state = 'S';
    int threads = 0, nice = 0;
    quint64 ticks = 0;    // processor time so far
    double cpu = 0;       // percent of all processors since the last round
    quint64 memory = 0;   // bytes that no other process uses
    quint64 shared = 0;
    QString name;         // of the program file
    QString file, command;
    QString unit;         // of systemd, such as "cron.service" or "session-2.scope"
    bool ofUser = false;  // the unit belongs to the user's own service manager
    bool plumbing = false; // part of the desktop's own services, such as sound and D-Bus

    // A pid is used again after a while, so this is what names a process for good.
    quint64 id() const { return start << 22 ^ quint64(pid); }
    bool stopped() const { return state == 'T' || state == 't'; }
};

class Processes : public QObject
{
    Q_OBJECT
public:
    static Processes *instance();

    const QHash<int, Process> &all() const { return m_all; }
    const Process *byId(quint64 id) const;
    static uint me();
    static quint64 allMemory(); // of the computer, in bytes

    double cpu() const { return m_cpu; }             // percent of all processors
    double kernelCpu() const { return m_kernelCpu; } // the part of the kernel's own threads
    int kernelThreads() const { return m_kernelThreads; }
    quint64 kernelTicks() const { return m_kernelTicks; }

    enum Speed { High, Normal, Low, Paused };
    Speed speed() const { return m_speed; }
    void setSpeed(Speed s);
    void refresh();  // now, without the numbers from the helper
    void next();     // one round: asks the helper first
    void rest(bool on); // reads only the computer as a whole, because nobody looks at the programs

Q_SIGNALS:
    void changed();

private:
    Processes();
    void readOnce(Process &p, int dir); // what does not change while a process runs
    QHash<int, Process> m_all;
    QTimer m_timer;
    Speed m_speed = Normal;
    bool m_asking = false, m_resting = false;
    quint64 m_ticks = 0, m_idle = 0, m_kernelTicks = 0;
    double m_cpu = 0, m_kernelCpu = 0;
    int m_kernelThreads = 0;
};
