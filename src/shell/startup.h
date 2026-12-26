// SPDX-License-Identifier: GPL-2.0-or-later
// Starts the programs that are registered to start at sign-in, and measures how much they use in their first seconds.
#pragma once
#include "common/autostart.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

class Startup : public QObject
{
    Q_OBJECT
public:
    // Only the first call after signing in does something, also if the taskbar has to start again.
    static void begin(QObject *parent);

private:
    explicit Startup(QObject *parent);
    void next();
    void measure();

    struct Program {
        QString id, group; // the folder of its group in the kernel, once it has one
        qint64 pid = 0, cpu = 0, disk = 0;
        QElapsedTimer since;
    };
    QList<StartupItem> m_waiting;
    QList<Program> m_running;
    QTimer m_measuring;
};
