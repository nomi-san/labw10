// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QObject>
#include <QVariantMap>

// Switches Bluetooth on and off through BlueZ. Pairing and connecting devices is not part of the shell yet.
class Bluetooth : public QObject
{
    Q_OBJECT
public:
    static Bluetooth *instance();
    bool available() const { return !m_adapter.isEmpty(); }
    bool enabled() const { return available() && m_powered; }
    void setEnabled(bool on);

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();
    void propertiesChanged(const QString &interface, const QVariantMap &values, const QStringList &);

private:
    Bluetooth();
    void set(const QString &adapter, bool powered);
    QString m_adapter; // D-Bus path of the first adapter
    bool m_powered = false;
};
