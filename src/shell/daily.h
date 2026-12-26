// SPDX-License-Identifier: GPL-2.0-or-later
// Has the picture of the day fetched, if the desktop or the lock screen shows it.
#pragma once
#include <QDateTime>
#include <QHash>
#include <QProcess>
#include <QTimer>

class Daily : public QObject
{
    Q_OBJECT
public:
    static Daily *instance();
    void refresh(); // after a change of the settings, and now and then

Q_SIGNALS:
    void arrived();

private:
    Daily();
    QProcess m_fetch;
    QTimer m_look;
    struct Try { QDateTime at; bool failed = false; };
    QHash<QString, Try> m_tries; // of each source
    QString m_source;
};
