// SPDX-License-Identifier: GPL-2.0-or-later
// The services that systemd knows: those of the system and those of the user.
#pragma once
#include <QHash>
#include <QObject>

struct Unit {
    QString name, description, path;
    bool running = false, ofUser = false;
};

class Units : public QObject
{
    Q_OBJECT
public:
    static Units *instance();
    // Without an answer yet, or for a unit that systemd does not know, this is empty.
    QString description(const QString &name, bool ofUser) const;
    void refresh();

Q_SIGNALS:
    void changed();

private:
    Units() { refresh(); }
    void ask(bool ofUser);
    QHash<QString, Unit> m_units[2]; // of the system, of the user
};
