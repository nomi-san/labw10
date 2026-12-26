// SPDX-License-Identifier: GPL-2.0-or-later
// How much every program uses the disks, the network and the graphics card. The helper knows this for all programs. Without it,
// Task Manager reads for itself what it may see: the user's own programs, and nothing about the network.
#pragma once
#include "scanner.h"

#include <QHash>
#include <QMap>
#include <QObject>
#include <functional>

class UsageReader : public QObject
{
    Q_OBJECT
public:
    static UsageReader *instance();

    struct Rates {
        double disk = 0;     // bytes per second
        double network = 0;  // bits per second
        double graphics = 0; // percent of the engine that is used most
        QString engine;      // its name, such as "GPU 0 - 3D"
        quint64 dedicated = 0, shared = 0; // memory of the graphics card, and memory of the computer that is used for graphics
    };
    // By the id of a process
    Rates of(quint64 process) const { return m_rates.value(process); }

    // Reads once more and then calls back.
    void read(std::function<void()> then);

    bool knowsNetwork() const { return m_network; }
    bool knowsGraphics() const { return m_graphics; } // whether the driver says what programs do
    bool complete() const { return m_helper; }        // for all programs, not only one's own

    // Percent for every engine of every card, all programs together, by the address of the card
    const QMap<QString, QMap<QString, double>> &engines() const { return m_engines; }
    static QString engineName(const QString &raw);
    // Bytes that all programs together have on a card, and in the computer's memory for it
    std::pair<quint64, quint64> cardMemory(const QString &address) const { return m_memory.value(address); }

private:
    UsageReader() = default;
    void readOwn(std::function<void()> then);
    void take(quint64 time, const std::vector<Usage> &usage, const std::vector<GraphicsUse> &graphics);

    struct Before {
        quint64 disk = 0, network = 0;
        QHash<QString, quint64> graphics; // by card and engine
    };
    QHash<quint64, Before> m_before;
    QHash<quint64, Rates> m_rates;
    QMap<QString, QMap<QString, double>> m_engines;
    QHash<QString, std::pair<quint64, quint64>> m_memory;
    Scanner m_own;
    quint64 m_time = 0;
    int m_waitForHelper = 0;
    bool m_ownBusy = false;
    bool m_helper = false, m_network = false, m_graphics = false;
};
