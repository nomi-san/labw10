// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>

// The kind of connection, for the symbol in the corner. It asks NetworkManager without waiting for the answer, so that a
// slow one cannot hold up the lock screen.
class NetworkState : public QObject
{
    Q_OBJECT
public:
    enum Kind { Unknown, Offline, Cable, Wifi };
    NetworkState();
    Kind kind() const { return m_kind; }
    int bars() const { return m_bars; } // of Wi-Fi, 0 to 4

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();

private:
    void set(Kind kind, int bars = 0);
    Kind m_kind = Unknown;
    int m_bars = 0;
};
