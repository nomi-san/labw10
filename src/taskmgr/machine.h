// SPDX-License-Identifier: GPL-2.0-or-later
// The computer as a whole: processor, memory, disks, network connections and graphics cards, with their last minute.
#pragma once
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>

// The values of the last 60 rounds and the one before
class History
{
public:
    static constexpr int length = 61;
    void add(double v)
    {
        if (m_values.size() == length)
            m_values.removeFirst();
        m_values << v;
    }
    const QList<double> &values() const { return m_values; } // the newest one is the last
    double last() const { return m_values.isEmpty() ? 0 : m_values.last(); }
    double highest() const;

private:
    QList<double> m_values;
};

struct Processor {
    QString name;
    History use, kernel;                // percent of all together
    QList<History> each, eachKernel;    // of every logical processor
    double speed = 0, baseSpeed = 0;    // GHz, 0 if not known
    int sockets = 0, cores = 0;
    quint64 cache[4] = {};              // bytes, of level 1 to 3
    bool virtualMachine = false, virtualization = false;
    quint64 files = 0;                  // open ones, of all programs
    quint64 upTime = 0;                 // seconds
};

struct Memory {
    quint64 total = 0, available = 0, free = 0, changed = 0, cached = 0, committed = 0, commitLimit = 0;
    quint64 compressed = 0;             // memory that holds compressed pages
    quint64 used() const { return total - available; }
    History use;                        // bytes
    // from the firmware, empty if it does not say
    quint64 installed = 0;
    QString speed, form;
    int slots_ = 0, slotsUsed = 0;
};

struct Disk {
    QString name;                       // such as "sda"
    int number = 0;
    History active, read, written;      // percent, bytes per second
    double response = 0;                // ms for one access
    QString model, type;
    quint64 size = 0, formatted = 0;
    bool system = false, swap = false;
};

struct Connection {
    enum Kind { Ethernet, WiFi, Tunnel };
    QString name;                       // such as "wlan0"
    Kind kind = Ethernet;
    History received, sent;             // bits per second
    double speed = 0;                   // bits per second that are possible, 0 if not known
    QString adapter;                    // what the hardware is called
    QString network, standard;          // of Wi-Fi, such as "802.11ax"
    int signal = -1;                    // of Wi-Fi, in percent
    QStringList addresses4, addresses6;
};

struct Card {
    QString address;                    // on the PCI bus
    int number = 0;
    QString name, driver;
    QMap<QString, History> engines;     // percent, by the driver's own names
    History dedicated, shared;          // bytes
    quint64 dedicatedTotal = 0, sharedTotal = 0;
    double use() const;
    int temperature = 0;                // degrees Celsius, 0 if not known
};

class Machine : public QObject
{
    Q_OBJECT
public:
    static Machine *instance();
    void refresh();

    const Processor &processor() const { return m_processor; }
    const Memory &memory() const { return m_memory; }
    const QList<Disk> &disks() const { return m_disks; }
    const QList<Connection> &connections() const { return m_connections; }
    // Only cards whose driver tells how they are used
    const QList<Card> &cards() const { return m_cards; }
    int rounds() const { return m_rounds; } // so far

    double diskActive() const;  // the busiest one, in percent
    double networkUse() const;  // of the connection to the internet, in percent

private:
    Machine();
    struct Counts {
        quint64 a[6] = {};
    };
    void readProcessor();
    void readMemory();
    void readDisks(double seconds);
    void readConnections(double seconds);
    void readCards();
    void askFirmware();
    void askDisks();
    void askAdapter(const QString &connection);

    Processor m_processor;
    Memory m_memory;
    QList<Disk> m_disks;
    QList<Connection> m_connections;
    QList<Card> m_cards;
    QHash<QString, Counts> m_before;
    QHash<QString, QString> m_adapters;
    QList<Counts> m_ticks; // of all processors together, then of each
    QString m_primary, m_diskNames;
    quint64 m_time = 0;
    int m_rounds = 0;
};
