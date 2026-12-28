// SPDX-License-Identifier: GPL-2.0-or-later
// How much power the computer may use for its speed. The service power-profiles-daemon does it, or tuned-ppd in its place.
#pragma once
#include <QList>
#include <QObject>
#include <QVariantMap>

class PowerMode : public QObject
{
    Q_OBJECT
public:
    enum Mode { BetterBattery, BetterPerformance, BestPerformance };
    static PowerMode *instance();
    static QString key(Mode mode); // as the service and the settings file call it
    static Mode fromKey(const QString &key); // BetterPerformance if there is no such mode

    const QList<Mode> &all() const { return m_all; } // that this computer has. Empty without the service.
    Mode now() const { return m_now; }
    void set(Mode mode);
    // A program such as a game can borrow a mode until it ends. Battery saver does that with the most economical one.
    bool isBorrowed() const { return m_borrowed; }
    void borrow(bool on);

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();
    void propertiesChanged(const QString &, const QVariantMap &, const QStringList &) { refresh(); }

private:
    PowerMode();
    void hold();
    QList<Mode> m_all;
    Mode m_now = BetterPerformance;
    bool m_borrowed = false;
    int m_setting = 0; // how many changes the service has not answered yet
    bool m_saving = false;
    uint m_receipt = 0; // to give the borrowed mode back
};
