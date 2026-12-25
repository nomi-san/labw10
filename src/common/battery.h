// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QVariantMap>
#include <QWidget>

// The battery as UPower reports it. present() is false on desktop PCs.
class Battery : public QObject
{
    Q_OBJECT
public:
    static Battery *instance();
    bool present() const { return m_present; }
    int percent() const { return m_percent; }
    bool charging() const { return m_state == 1 || m_state == 4 || m_state == 5; }
    QString symbol() const; // name for Labw10::symbol()
    QString summary() const;

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();
    void propertiesChanged(const QString &, const QVariantMap &, const QStringList &) { refresh(); }

private:
    Battery();
    bool m_present = false;
    int m_percent = 0, m_state = 0;
    qint64 m_toEmpty = 0, m_toFull = 0;
};

class BatteryPanel : public QWidget
{
    Q_OBJECT
public:
    BatteryPanel();
    QSize sizeHint() const override { return {360, 112}; }

protected:
    void paintEvent(QPaintEvent *) override;
};
