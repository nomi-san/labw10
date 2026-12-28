// SPDX-License-Identifier: GPL-2.0-or-later
// Programs such as browsers and video players say here that the screen has to stay on, or only that the computer must not sleep.
// Those that talk to labwc about it do not need this.
#pragma once
#include <QDBusServiceWatcher>
#include <QDBusVirtualObject>
#include <QList>

class Awake : public QDBusVirtualObject
{
    Q_OBJECT
public:
    explicit Awake(QObject *parent);
    bool screen() const;
    bool computer() const { return !m_wishes.isEmpty(); }

    QString introspect(const QString &path) const override;
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override;

Q_SIGNALS:
    void changed();
    void touched(); // a program says that somebody is there

private:
    struct Wish {
        uint number;
        QString from;
        bool screen;
    };
    QList<Wish> m_wishes;
    QDBusServiceWatcher m_programs;
    uint m_last = 0;
};
