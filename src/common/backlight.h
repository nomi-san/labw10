// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>

// The brightness of a laptop's screen. logind changes it for us, which needs no special rights.
class Backlight : public QObject
{
    Q_OBJECT
public:
    static Backlight *instance();
    bool available() const { return m_max > 0; }
    int percent() const { return available() ? qRound(100.0 * m_now / m_max) : 0; }
    void setPercent(int percent); // never quite dark
    void refresh();               // the computer's own keys can change it too

Q_SIGNALS:
    void changed();

private:
    Backlight();
    int read(const char *file) const;
    QString m_folder, m_name;
    int m_max = 0, m_now = 0;
};
