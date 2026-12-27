// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/scroll.h"

#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QWidget>

struct BluetoothDevice {
    QString path, name, symbol, error;
    bool paired = false, connected = false, busy = false;
};

// Bluetooth through BlueZ: the adapter's switch, the devices around and pairing with them.
class Bluetooth : public QObject
{
    Q_OBJECT
public:
    static Bluetooth *instance();
    bool available() const { return !m_adapter.isEmpty() || m_blocked; }
    bool enabled() const { return m_powered; }
    void setEnabled(bool on);

    const QList<BluetoothDevice> &devices() const { return m_devices; } // paired ones first
    void search(bool on); // looks for new devices as long as it is on
    void connectTo(const QString &device); // pairs first if necessary
    void disconnectFrom(const QString &device);
    void forget(const QString &device);

    // What pairing wants from the user: compare a code with the one on the device, or type it there.
    struct Question { enum Kind { None, Compare, Type } kind = None; QString device, code; };
    const Question &question() const { return m_question; }
    void answer(bool yes);

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();
    void propertiesChanged(const QString &interface, const QVariantMap &values, const QStringList &);

private:
    friend class BluetoothAgent;
    Bluetooth();
    void fetch();
    void start();
    void setPowered(bool on);
    void remember(bool off);
    void registerAgent();
    void ask(const Question &q) { m_question = q; Q_EMIT changed(); }
    void finish(const QString &device, const QString &error = {});
    void call(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments, int timeout, std::function<void(const QDBusMessage &)> done);
    void connectPaired(const QString &device);

    QString m_adapter; // D-Bus path of the first adapter
    bool m_powered = false, m_search = false, m_searching = false;
    bool m_blocked = false; // there is no adapter, but only because it was switched off
    bool m_off = false;     // the user has switched it off
    int m_tries = 0;        // how often to try yet to switch it on
    QList<BluetoothDevice> m_devices;
    QSet<QString> m_busy;
    QHash<QString, QString> m_errors;
    Question m_question;
    QDBusMessage m_pending; // BlueZ's question, until the user answers
    QTimer m_later;
};

class BluetoothPanel : public QWidget
{
    Q_OBJECT
public:
    BluetoothPanel();
    QSize sizeHint() const override;
    void reset();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_mouse = {-1, -1}; update(); }
    void wheelEvent(QWheelEvent *) override;

private:
    struct Row { BluetoothDevice device; QRect rect; };
    void place();
    int listHeight() const;
    QRect button(const Row &r, int i) const; // counted from the right
    QStringList buttons(const Row &r) const;

    QList<Row> m_rows;
    QString m_open;
    QPoint m_mouse{-1, -1};
    int m_total = 0;
    OverlayBar *m_bar = new OverlayBar(OverlayBar::dark, this);
};
