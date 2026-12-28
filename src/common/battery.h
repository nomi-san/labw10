// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QVariantMap>

// The battery as UPower reports it. present() is false on desktop PCs.
class Battery : public QObject
{
    Q_OBJECT
public:
    static Battery *instance();
    bool known() const { return m_known; } // false until UPower has answered
    bool present() const { return m_present; }
    bool onBattery() const { return m_present && m_onBattery; } // and not plugged in
    int percent() const { return m_percent; }
    bool low() const { return onBattery() && m_percent <= 10; }
    bool veryLow() const { return onBattery() && m_percent <= 5; }
    QString symbol() const; // name for Labw10::symbol()
    QString time() const; // for the popup, such as "6 hours 43 minutes" and "remaining" in a second line
    QString summary() const; // for the tooltip, such as "6 hr 43 min (57%) remaining"

    // Battery saver is on from a level that the user has set. What the user says instead counts until the next charge. The shell does
    // everything that belongs to it.
    bool saving() const;
    void setSaving(bool on);

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();
    void propertiesChanged(const QString &, const QVariantMap &, const QStringList &) { refresh(); }

private:
    Battery();
    void ask(const QString &path, const QString &interface, void (Battery::*take)(const QVariantMap &));
    void takeBattery(const QVariantMap &v);
    void takeComputer(const QVariantMap &v) { m_onBattery = v.value(QStringLiteral("OnBattery")).toBool(); }
    bool m_known = false, m_present = false, m_onBattery = false;
    int m_percent = 0, m_state = 0;
    qint64 m_toEmpty = 0, m_toFull = 0;
};
