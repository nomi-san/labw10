// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/scroll.h"

#include <QTimer>
#include <QWidget>

class QLineEdit;

// What the tray shows about the network, from NetworkManager.
class Network : public QObject
{
    Q_OBJECT
public:
    static Network *instance();
    QString icon() const;    // name for Look::shellIcon()
    QString summary() const; // for the tooltip
    static bool available(); // NetworkManager is running

Q_SIGNALS:
    void changed();

private:
    Network();
    void watchDevices();
    QTimer m_later;
};

// The network popup: wired status, Wi-Fi networks, and connecting to them
class NetworkPanel : public QWidget
{
    Q_OBJECT
public:
    NetworkPanel();
    QSize sizeHint() const override;
    void reset();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_mouse = {-1, -1}; update(); }
    void wheelEvent(QWheelEvent *) override;

private:
    struct Row {
        QString icon, name, status, ssid, device, accessPoint, active, saved;
        bool wifi = false, secure = false, connected = false, busy = false;
        int strength = 0;
        QRect rect;
    };
    void refresh();
    void place();
    void deviceChanged(int state);
    void connectTo(const Row &r, const QString &password = {});
    QRect button(const Row &r, int i) const; // counted from the right
    int listHeight() const;

    QList<Row> m_rows;
    QString m_open;     // the row that shows its buttons
    bool m_asking = false, m_auto = true, m_typed = false;
    QString m_new; // the profile made for the current attempt; dropped again if the password is wrong
    QString m_error;
    QLineEdit *m_password;
    QPoint m_mouse{-1, -1};
    int m_total = 0;
    OverlayBar *m_bar = new OverlayBar(OverlayBar::dark, this);
};
